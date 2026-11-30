//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccBuildingOutlines.h"

#include <algorithm>
#include <cfloat>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <functional>
#include <map>
#include <numeric>
#include <set>
#include <utility>


namespace BuildingOutlines
{

namespace
{
	const double PI = 3.14159265358979323846;

	inline bool isNaN( float v ) { return std::isnan( v ); }

	// ------------------------------------------------------------------
	// Morphology with a 3 x 3 square, done separably. Cells outside the
	// grid are ignored, so buildings at the edge of the data are not eaten.
	// ------------------------------------------------------------------
	void dilate( std::vector<unsigned char>& mask, int cols, int rows )
	{
		std::vector<unsigned char> tmp( mask.size(), 0 );
		for ( int y = 0; y < rows; ++y )
		{
			const size_t row = static_cast<size_t>( y ) * cols;
			for ( int x = 0; x < cols; ++x )
			{
				unsigned char v = mask[row + x];
				if ( x > 0 )        v |= mask[row + x - 1];
				if ( x + 1 < cols ) v |= mask[row + x + 1];
				tmp[row + x] = v;
			}
		}
		for ( int y = 0; y < rows; ++y )
		{
			const size_t row = static_cast<size_t>( y ) * cols;
			for ( int x = 0; x < cols; ++x )
			{
				unsigned char v = tmp[row + x];
				if ( y > 0 )        v |= tmp[row - cols + x];
				if ( y + 1 < rows ) v |= tmp[row + cols + x];
				mask[row + x] = v;
			}
		}
	}

	void erode( std::vector<unsigned char>& mask, int cols, int rows )
	{
		std::vector<unsigned char> tmp( mask.size(), 0 );
		for ( int y = 0; y < rows; ++y )
		{
			const size_t row = static_cast<size_t>( y ) * cols;
			for ( int x = 0; x < cols; ++x )
			{
				unsigned char v = mask[row + x];
				if ( x > 0 )        v &= mask[row + x - 1];
				if ( x + 1 < cols ) v &= mask[row + x + 1];
				tmp[row + x] = v;
			}
		}
		for ( int y = 0; y < rows; ++y )
		{
			const size_t row = static_cast<size_t>( y ) * cols;
			for ( int x = 0; x < cols; ++x )
			{
				unsigned char v = tmp[row + x];
				if ( y > 0 )        v &= tmp[row - cols + x];
				if ( y + 1 < rows ) v &= tmp[row + cols + x];
				mask[row + x] = v;
			}
		}
	}

	//! Fills empty regions that do not reach the edge of the grid and are smaller than maxCells
	size_t fillSmallHoles( std::vector<unsigned char>& mask, int cols, int rows, size_t maxCells, size_t& courtyards,
	                       const std::vector<unsigned char>* seen = nullptr, size_t maxUnseenCells = 0,
	                       size_t* unseenFilled = nullptr, int minCourtyardHalfWidth = 0 )
	{
		courtyards = 0;
		// a hole narrower than a courtyard can be (no cell has a full square of hole cells of
		// the given half width around it): an arcade, a light well, the gap behind a parapet
		auto isThin = [&]( const std::vector<size_t>& members, const std::vector<int>& regionOf, int id )
		{
			if ( minCourtyardHalfWidth <= 0 )
			{
				return false;
			}
			const int k = minCourtyardHalfWidth;
			for ( size_t i : members )
			{
				const int x = static_cast<int>( i % cols );
				const int y = static_cast<int>( i / cols );
				if ( x < k || y < k || x + k >= cols || y + k >= rows )
				{
					continue;
				}
				bool full = true;
				for ( int dy = -k; dy <= k && full; ++dy )
				{
					for ( int dx = -k; dx <= k; ++dx )
					{
						if ( regionOf[static_cast<size_t>( y + dy ) * cols + ( x + dx )] != id )
						{
							full = false;
							break;
						}
					}
				}
				if ( full )
				{
					return false;
				}
			}
			return true;
		};
		std::vector<int> region( mask.size(), -1 );
		std::vector<size_t> stack;
		std::vector<size_t> members;
		size_t filled = 0;
		int    id     = 0;

		for ( size_t start = 0; start < mask.size(); ++start )
		{
			if ( mask[start] || region[start] >= 0 )
			{
				continue;
			}
			bool touchesEdge = false;
			members.clear();
			stack.clear();
			stack.push_back( start );
			region[start] = id;
			while ( !stack.empty() )
			{
				const size_t i = stack.back();
				stack.pop_back();
				members.push_back( i );
				const int x = static_cast<int>( i % cols );
				const int y = static_cast<int>( i / cols );
				if ( x == 0 || y == 0 || x == cols - 1 || y == rows - 1 )
				{
					touchesEdge = true;
				}
				const int nx[4] = { x - 1, x + 1, x, x };
				const int ny[4] = { y, y, y - 1, y + 1 };
				for ( int k = 0; k < 4; ++k )
				{
					if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows )
					{
						continue;
					}
					const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
					if ( !mask[j] && region[j] < 0 )
					{
						region[j] = id;
						stack.push_back( j );
					}
				}
			}
			++id;
			if ( touchesEdge )
			{
				continue;
			}
			// closed in by walls and never seen into (no ground inside): the inside of a building
			bool unseenInside = false;
			if ( seen && members.size() >= maxCells && members.size() < maxUnseenCells )
			{
				size_t seenCount = 0;
				for ( size_t i : members )
				{
					seenCount += ( *seen )[i] ? 1 : 0;
				}
				unseenInside = ( seenCount < 0.35 * members.size() );
			}
			if ( members.size() < maxCells || unseenInside || ( seen && members.size() < maxUnseenCells && isThin( members, region, id - 1 ) ) )
			{
				for ( size_t i : members )
				{
					mask[i] = 1;
				}
				filled += members.size();
				if ( unseenInside && unseenFilled )
				{
					++( *unseenFilled );
				}
			}
			else
			{
				++courtyards;
			}
		}
		return filled;
	}

	template <typename Joins>
	int labelParts( const std::vector<unsigned char>& mask, int cols, int rows, Joins joins, std::vector<int>& labels );

	//! The inside of buildings that were only scanned from outside (ground or mobile scans):
	//! an area where the ground was never seen, walled in on most of its border. Gaps in the
	//! walls (a door, a stretch hidden behind a tree) count as open only where the ground
	//! outside was seen, and narrow leaks (up to 'throat' cells wide) into an unseen yard are
	//! cut before the border is judged. 'groundSeen' marks the cells where the ground itself
	//! was seen (not a wall or a roof above it).
	size_t fillWalledInsides( std::vector<unsigned char>& mask, const std::vector<unsigned char>& groundSeen,
	                          const std::vector<float>& tall, // top height per cell (NaN = nothing tall): walls rejected as rough still enclose
	                          int cols, int rows, size_t minCells, size_t maxCells, int throat, double minWallShare,
	                          std::vector<unsigned char>& filledCells, std::vector<float>& fillHeight,
	                          const std::vector<float>& tallAbove, double minWallHeight, bool fillYards )
	{
		const size_t n = mask.size();
		filledCells.assign( n, 0 );
		fillHeight.assign( n, std::numeric_limits<float>::quiet_NaN() );
		// walls: the building cells, and anything tall. Seen from above a wall's top is ragged, so the
		// roof test often drops it, but it still closes the building in.
		std::vector<unsigned char> barrier( mask );
		if ( tall.size() == n )
		{
			for ( size_t i = 0; i < n; ++i )
			{
				if ( !isNaN( tall[i] ) ) barrier[i] = 1;
			}
		}
		// where the ground was really seen: a few ground points in a 3 x 3 neighbourhood. A yard
		// seen from the street passes everywhere; the odd point that got inside a building
		// through a door or a window does not.
		std::vector<unsigned char> open( n, 0 );
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				int count = 0;
				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int nx = x + dx, ny = y + dy;
						if ( nx >= 0 && ny >= 0 && nx < cols && ny < rows && groundSeen[static_cast<size_t>( ny ) * cols + nx] )
						{
							++count;
						}
					}
				}
				open[static_cast<size_t>( y ) * cols + x] = ( count >= 4 ) ? 1 : 0;
			}
		}
		// unseen: no wall, no roof, no ground
		std::vector<unsigned char> unseen( n, 0 );
		for ( size_t i = 0; i < n; ++i )
		{
			unseen[i] = ( !barrier[i] && ( fillYards || !open[i] ) ) ? 1 : 0;
		}
		// cut the leaks: only what survives an erosion by 'throat' cells seeds a region
		std::vector<unsigned char> core( unseen );
		for ( int i = 0; i < throat; ++i ) erode( core, cols, rows );
		std::vector<int> region;
		const int count = labelParts( core, cols, rows, []( size_t, size_t ) { return true; }, region );
		if ( count == 0 )
		{
			return 0;
		}
		// grow the regions back inside the unseen cells (each cell to the first region that reaches it)
		std::vector<size_t> frontier;
		for ( size_t i = 0; i < n; ++i )
		{
			if ( region[i] != 0 ) frontier.push_back( i );
		}
		for ( int round = 0; round < throat + 2 && !frontier.empty(); ++round )
		{
			std::vector<size_t> next;
			for ( size_t i : frontier )
			{
				const int x = static_cast<int>( i % cols );
				const int y = static_cast<int>( i / cols );
				const int nx[4] = { x - 1, x + 1, x, x };
				const int ny[4] = { y, y, y - 1, y + 1 };
				for ( int k = 0; k < 4; ++k )
				{
					if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
					const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
					if ( unseen[j] && region[j] == 0 )
					{
						region[j] = region[i];
						next.push_back( j );
					}
				}
			}
			frontier.swap( next );
		}
		// size, edge contact and border of every region; the wall cells along each border
		std::vector<size_t>        cells( count + 1, 0 ), wall( count + 1, 0 ), ground( count + 1, 0 ), perimeter( count + 1, 0 );
		std::vector<unsigned char> edge( count + 1, 0 );
		std::vector<std::vector<size_t>> wallCells( count + 1 );
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				const int    r = region[i];
				if ( r == 0 ) continue;
				++cells[r];
				if ( x == 0 || y == 0 || x == cols - 1 || y == rows - 1 ) edge[r] = 1;
				const int nx[4] = { x - 1, x + 1, x, x };
				const int ny[4] = { y, y, y - 1, y + 1 };
				bool onBorder = false;
				for ( int k = 0; k < 4; ++k )
				{
					if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
					const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
					if ( region[j] == r ) continue;
					onBorder = true;
					if ( barrier[j] )
					{
						++wall[r];
						wallCells[r].push_back( j );
					}
					else if ( open[j] )
					{
						++ground[r];
					}
				}
				if ( onBorder ) ++perimeter[r];
			}
		}
		// candidates: walled in on most of their border
		std::vector<int> order;
		for ( int r = 1; r <= count; ++r )
		{
			if ( edge[r] || cells[r] < minCells || cells[r] > maxCells ) continue;
			const size_t border = wall[r] + ground[r];
			if ( border == 0 || wall[r] < minWallShare * border ) continue;
			// the walls round it: a yard behind a boundary wall or a fence (walls a person's height) is not a building
			// seen from outside (walls of a storey or more, 3 m and up)
			if ( tallAbove.size() == n && minWallHeight > 0.0 )
			{
				// the tallest thing within a metre outward of each border cell (the facade stands behind its awning or
				// five-foot way); a yard's boundary wall or fence has nothing taller behind it
				std::vector<float> heights;
				const int reach = std::max( 1, throat * 2 );
				for ( size_t j : wallCells[r] )
				{
					const int x = static_cast<int>( j % cols ), y = static_cast<int>( j / cols );
					float best = std::numeric_limits<float>::quiet_NaN();
					for ( int dy = -reach; dy <= reach; ++dy )
					{
						for ( int dx = -reach; dx <= reach; ++dx )
						{
							const int nx = x + dx, ny = y + dy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							const size_t k = static_cast<size_t>( ny ) * cols + nx;
							if ( region[k] == r || isNaN( tallAbove[k] ) ) continue;
							if ( isNaN( best ) || tallAbove[k] > best ) best = tallAbove[k];
						}
					}
					if ( !isNaN( best ) ) heights.push_back( best );
				}
				if ( !heights.empty() )
				{
					std::nth_element( heights.begin(), heights.begin() + static_cast<long>( heights.size() / 2 ), heights.end() );
					const float median = heights[heights.size() / 2];
#ifdef RT_FULL
					{
						double cx = 0, cy = 0; size_t maskWalls = 0;
						for ( size_t i = 0; i < n; ++i ) if ( region[i] == r ) { cx += i % cols; cy += i / cols; }
						for ( size_t j : wallCells[r] ) if ( mask[j] ) ++maskWalls;
						fprintf( stderr, "WALLEDIN region %d: %zu cells at (%.0f, %.0f), border %zu (walls %zu, of them building %zu), median wall top %.2f m\n", r, cells[r], cx / cells[r], cy / cells[r], border, wall[r], maskWalls, median );
					}
#endif
					if ( median < minWallHeight ) continue;
				}
			}
			// a building's inside is compact; an unseen yard winding between buildings and
			// trees is not (a 1 : 10 rectangle scores 0.02)
			const double compact = static_cast<double>( cells[r] ) / ( static_cast<double>( perimeter[r] ) * perimeter[r] );
			if ( compact < 0.02 ) continue;
			order.push_back( r );
		}
		std::vector<unsigned char> candidate( count + 1, 0 );
		for ( int r : order ) candidate[r] = 1;
		// the unseen gap between two buildings is walled in too, but its walls are the other
		// buildings' walls: most of its border has another walled-in area right behind it.
		// A building shares at most a wall or two with its neighbours.
		std::vector<unsigned char> fill( count + 1, 0 );
		std::vector<int>           visited( n, -1 );
		size_t filled = 0;
		for ( int r : order )
		{
			size_t backed = 0;
			for ( size_t start = 0; start < wallCells[r].size(); ++start )
			{
				// walk through the wall (up to 4 m) looking for another walled-in area behind it
				const int stamp = static_cast<int>( start ) + r * 100000; // unique per start cell
				std::vector<size_t> walk( 1, wallCells[r][start] );
				visited[wallCells[r][start]] = stamp;
				bool found = false;
				for ( int depth = 0; depth < 4 * throat && !walk.empty() && !found; ++depth )
				{
					std::vector<size_t> next;
					for ( size_t i : walk )
					{
						const int x = static_cast<int>( i % cols );
						const int y = static_cast<int>( i / cols );
						const int nx[4] = { x - 1, x + 1, x, x };
						const int ny[4] = { y, y, y - 1, y + 1 };
						for ( int k = 0; k < 4 && !found; ++k )
						{
							if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
							const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
							const int    o = region[j];
							if ( o != 0 && o != r && candidate[o] )
							{
								found = true;
							}
							else if ( ( barrier[j] || ( o == 0 && !open[j] ) ) && visited[j] != stamp )
							{
								// through the wall and any unseen strip along it
								visited[j] = stamp;
								next.push_back( j );
							}
						}
						if ( found ) break;
					}
					walk.swap( next );
				}
				if ( found ) ++backed;
			}
			if ( backed > 0.6 * wall[r] )
			{
				continue; // the gap between buildings
			}
			fill[r] = 1;
			++filled;
		}
		// pockets of the same building: inner walls, machinery and stairs split the unseen inside
		// into pieces, and only the big ones pass the tests above. A fully walled-in pocket (next to
		// no seen ground) within a couple of metres of a filled inside, through walls, joins it,
		// whatever its size; repeated, so a chain of rooms is taken in.
		if ( filled )
		{
			for ( int round = 0; round < 20; ++round )
			{
				// the filled insides, grown by 2 m through walls and unseen cells
				std::vector<unsigned char> near( n, 0 );
				std::vector<size_t> front;
				for ( size_t i = 0; i < n; ++i )
				{
					if ( region[i] != 0 && fill[region[i]] ) { near[i] = 1; front.push_back( i ); }
				}
				for ( int depth = 0; depth < 2 * throat && !front.empty(); ++depth )
				{
					std::vector<size_t> next;
					for ( size_t i : front )
					{
						const int x = static_cast<int>( i % cols );
						const int y = static_cast<int>( i / cols );
						const int nx[4] = { x - 1, x + 1, x, x };
						const int ny[4] = { y, y, y - 1, y + 1 };
						for ( int k = 0; k < 4; ++k )
						{
							if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
							const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
							if ( near[j] || open[j] ) continue;
							near[j] = 1;
							next.push_back( j );
						}
					}
					front.swap( next );
				}
				std::vector<unsigned char> touches( count + 1, 0 );
				for ( size_t i = 0; i < n; ++i )
				{
					if ( near[i] && region[i] != 0 ) touches[region[i]] = 1;
				}
				size_t added = 0;
				for ( int r = 1; r <= count; ++r )
				{
					// rooms only: a big walled-in area next to a building is its own thing (a covered
					// passage, the gap to the next building) and was judged on its own above
					if ( fill[r] || !touches[r] || edge[r] || cells[r] >= 2 * minCells ) continue;
					const size_t border = wall[r] + ground[r];
					if ( border == 0 || ground[r] > 0.1 * border ) continue; // it sees the yard: not a room
					fill[r] = 1;
					++added;
				}
				if ( added == 0 ) break;
			}
		}
		if ( filled )
		{
			// the height of each filled inside: the middle height of the walls around it, so a
			// walls-only building joins its own walls and not a neighbour at another height
			std::vector<float> regionHeight( count + 1, std::numeric_limits<float>::quiet_NaN() );
			if ( tall.size() == n )
			{
				for ( int r = 1; r <= count; ++r )
				{
					if ( !fill[r] ) continue;
					std::vector<float> heights;
					for ( size_t j : wallCells[r] )
					{
						if ( !isNaN( tall[j] ) ) heights.push_back( tall[j] );
					}
					if ( heights.empty() ) continue;
					std::nth_element( heights.begin(), heights.begin() + static_cast<long>( heights.size() / 2 ), heights.end() );
					regionHeight[r] = heights[heights.size() / 2];
				}
			}
			std::vector<size_t> band;
			for ( size_t i = 0; i < n; ++i )
			{
				if ( region[i] != 0 && fill[region[i]] )
				{
					mask[i]        = 1;
					filledCells[i] = 1;
					fillHeight[i]  = regionHeight[region[i]];
					band.push_back( i );
				}
			}
			// the walls around a filled inside belong to the building, rough tops and all
			for ( int depth = 0; depth < throat + 1 && !band.empty(); ++depth )
			{
				std::vector<size_t> next;
				for ( size_t i : band )
				{
					const int x = static_cast<int>( i % cols );
					const int y = static_cast<int>( i / cols );
					const int nx[4] = { x - 1, x + 1, x, x };
					const int ny[4] = { y, y, y - 1, y + 1 };
					for ( int k = 0; k < 4; ++k )
					{
						if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
						const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
						if ( barrier[j] && !mask[j] )
						{
							mask[j] = 1;
							next.push_back( j );
						}
					}
				}
				band.swap( next );
			}
		}
		return filled;
	}

	//! 4-connected flood fill of 'mask' into parts. Two neighbours join when
	//! 'joins(a, b)' says so. Returns the number of parts; labels start at 1.
	template <typename Joins>
	int labelParts( const std::vector<unsigned char>& mask, int cols, int rows, Joins joins, std::vector<int>& labels )
	{
		labels.assign( mask.size(), 0 );
		std::vector<size_t> stack;
		int count = 0;
		for ( size_t start = 0; start < mask.size(); ++start )
		{
			if ( !mask[start] || labels[start] != 0 )
			{
				continue;
			}
			++count;
			labels[start] = count;
			stack.clear();
			stack.push_back( start );
			while ( !stack.empty() )
			{
				const size_t i = stack.back();
				stack.pop_back();
				const int x = static_cast<int>( i % cols );
				const int y = static_cast<int>( i / cols );
				const int nx[4] = { x - 1, x + 1, x, x };
				const int ny[4] = { y, y, y - 1, y + 1 };
				for ( int k = 0; k < 4; ++k )
				{
					if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows )
					{
						continue;
					}
					const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
					if ( mask[j] && labels[j] == 0 && joins( i, j ) )
					{
						labels[j] = count;
						stack.push_back( j );
					}
				}
			}
		}
		return count;
	}

	int findRoot( std::vector<int>& parent, int a )
	{
		while ( parent[a] != a )
		{
			parent[a] = parent[parent[a]];
			a = parent[a];
		}
		return a;
	}

	//! Merges parts that are too small, or boxed in by other parts (a plant room
	//! on a roof, a tower's lift shaft), into the neighbour they share most border with.
	//! How thick each part is, per label: the steps from its cells to the part's edge (4-connected),
	//! taken at the 90th percentile - a strip with one wider corner still counts as a strip
	std::vector<int> partThickness( const std::vector<int>& labels, int count, int cols, int rows )
	{
		std::vector<int> dist( labels.size(), -1 ), thickest( static_cast<size_t>( count ) + 1, 0 );
		std::vector<size_t> frontier;
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				const int    a = labels[i];
				if ( a == 0 ) continue;
				const bool edge = x == 0 || y == 0 || x == cols - 1 || y == rows - 1
				                  || labels[i - 1] != a || labels[i + 1] != a || labels[i - cols] != a || labels[i + cols] != a;
				if ( edge ) { dist[i] = 1; frontier.push_back( i ); }
			}
		}
		for ( int d = 1; !frontier.empty(); ++d )
		{
			std::vector<size_t> next;
			for ( size_t i : frontier )
			{
				const int a = labels[i];
				thickest[static_cast<size_t>( a )] = std::max( thickest[static_cast<size_t>( a )], d );
				const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
				const size_t nb[4] = { i - 1, i + 1, i - cols, i + cols };
				const bool   ok[4] = { x > 0, x + 1 < cols, y > 0, y + 1 < rows };
				for ( int k = 0; k < 4; ++k )
				{
					if ( ok[k] && labels[nb[k]] == a && dist[nb[k]] < 0 ) { dist[nb[k]] = d + 1; next.push_back( nb[k] ); }
				}
			}
			frontier.swap( next );
		}
		std::vector<std::vector<int>> per( static_cast<size_t>( count ) + 1 );
		for ( size_t i = 0; i < labels.size(); ++i ) if ( labels[i] > 0 && dist[i] > 0 ) per[static_cast<size_t>( labels[i] )].push_back( dist[i] );
		for ( size_t a = 1; a < per.size(); ++a )
		{
			std::vector<int>& v = per[a];
			if ( v.empty() ) continue;
			const size_t k = std::min( v.size() - 1, v.size() * 9 / 10 );
			std::nth_element( v.begin(), v.begin() + static_cast<long>( k ), v.end() );
			thickest[a] = v[k];
		}
		return thickest;
	}

	size_t mergeParts( std::vector<int>& labels, int& count, const std::vector<unsigned char>& mask,
	                   int cols, int rows, size_t minCells, int thinCells = 0, const std::vector<float>* height = nullptr,
	                   double tallerThan = 0.0, const std::vector<float>* ground = nullptr, double lowPart = 0.0 )
	{
		size_t merged = 0;
		for ( int round = 0; round < 50; ++round )
		{
			// how high each part stands above the ground (median of its cells): a small part only a car's
			// height above the ground, beside a building more than twice its height, is a car, a bin or a
			// bush against the wall - not part of the building (with a low min_height the TSS indoor/outdoor
			// scan's parked cars joined it, and its walls and side views went round them)
			std::vector<float> above;
			if ( ground && height && lowPart > 0.0 && ground->size() == labels.size() && height->size() == labels.size() )
			{
				std::vector<std::vector<float>> per( static_cast<size_t>( count ) + 1 );
				for ( size_t i = 0; i < labels.size(); ++i )
				{
					if ( labels[i] > 0 && !isNaN( ( *height )[i] ) && !isNaN( ( *ground )[i] ) )
						per[static_cast<size_t>( labels[i] )].push_back( ( *height )[i] - ( *ground )[i] );
				}
				above.assign( static_cast<size_t>( count ) + 1, std::numeric_limits<float>::quiet_NaN() );
				for ( size_t a = 1; a < per.size(); ++a )
				{
					if ( per[a].empty() ) continue;
					std::nth_element( per[a].begin(), per[a].begin() + static_cast<long>( per[a].size() / 2 ), per[a].end() );
					above[a] = per[a][per[a].size() / 2];
				}
			}
			// a part only a few metres thick and at least as tall as the building it touches (a street
			// facade scanned from the road, standing in front of lower roofs behind it) is the front of
			// that building, not a building of its own. A car, a canopy or a porch against a wall is
			// thin too, but lower than the building: it stays apart
			const std::vector<int> thickness = ( thinCells > 0 && height ) ? partThickness( labels, count, cols, rows ) : std::vector<int>();
			std::vector<float> partHeight;
			if ( !thickness.empty() )
			{
				std::vector<std::vector<float>> per( static_cast<size_t>( count ) + 1 );
				for ( size_t i = 0; i < labels.size(); ++i ) if ( labels[i] > 0 && !isNaN( ( *height )[i] ) ) per[static_cast<size_t>( labels[i] )].push_back( ( *height )[i] );
				partHeight.assign( static_cast<size_t>( count ) + 1, std::numeric_limits<float>::quiet_NaN() );
				for ( size_t a = 1; a < per.size(); ++a )
				{
					if ( per[a].empty() ) continue;
					std::nth_element( per[a].begin(), per[a].begin() + static_cast<long>( per[a].size() / 2 ), per[a].end() );
					partHeight[a] = per[a][per[a].size() / 2];
				}
			}
			std::vector<size_t>        cells( count + 1, 0 );
			std::vector<unsigned char> open( count + 1, 0 ); // touches ground or the edge of the data
			std::map<std::pair<int, int>, size_t> shared;

			for ( int y = 0; y < rows; ++y )
			{
				for ( int x = 0; x < cols; ++x )
				{
					const size_t i = static_cast<size_t>( y ) * cols + x;
					const int    a = labels[i];
					if ( a == 0 )
					{
						continue;
					}
					++cells[a];
					if ( x == 0 || y == 0 || x == cols - 1 || y == rows - 1 )
					{
						open[a] = 1;
					}
					const int nx[4] = { x - 1, x + 1, x, x };
					const int ny[4] = { y, y, y - 1, y + 1 };
					for ( int k = 0; k < 4; ++k )
					{
						if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows )
						{
							continue;
						}
						const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
						const int    b = labels[j];
						if ( !mask[j] || b == 0 )
						{
							open[a] = 1;
						}
						else if ( b != a && k % 2 == 1 ) // each pair once per direction
						{
							++shared[{ std::min( a, b ), std::max( a, b ) }];
						}
					}
				}
			}

			// best neighbour of each part
			std::vector<int>    best( count + 1, 0 );
			std::vector<size_t> bestLength( count + 1, 0 );
			for ( const auto& entry : shared )
			{
				const int a = entry.first.first;
				const int b = entry.first.second;
				if ( entry.second > bestLength[a] ) { bestLength[a] = entry.second; best[a] = b; }
				if ( entry.second > bestLength[b] ) { bestLength[b] = entry.second; best[b] = a; }
			}

			std::vector<int> order;
			for ( int a = 1; a <= count; ++a )
			{
				const bool thin = !thickness.empty() && thickness[static_cast<size_t>( a )] <= thinCells
				                  && !isNaN( partHeight[static_cast<size_t>( a )] ) && !isNaN( partHeight[static_cast<size_t>( best[a] )] )
				                  && partHeight[static_cast<size_t>( a )] >= partHeight[static_cast<size_t>( best[a] )] - tallerThan;
				const bool lowBeside = !above.empty() && best[a] != 0 && open[a] && !thin && !isNaN( above[static_cast<size_t>( a )] )
				                       && !isNaN( above[static_cast<size_t>( best[a] )] ) && above[static_cast<size_t>( a )] < lowPart
				                       && above[static_cast<size_t>( best[a] )] > 2.0f * above[static_cast<size_t>( a )];
				if ( best[a] != 0 && ( cells[a] < minCells || !open[a] || thin ) && !lowBeside )
				{
					order.push_back( a );
				}
			}
			if ( order.empty() )
			{
				break;
			}
			std::sort( order.begin(), order.end(), [&]( int a, int b ) { return cells[a] < cells[b]; } );

			std::vector<int> parent( count + 1 );
			std::iota( parent.begin(), parent.end(), 0 );
			std::vector<unsigned char> touched( count + 1, 0 );
			for ( int a : order )
			{
				const int b = best[a];
				if ( touched[a] || touched[b] )
				{
					continue; // settle chains over several rounds, with fresh borders
				}
				parent[findRoot( parent, a )] = findRoot( parent, b );
				touched[a] = touched[b] = 1;
				++merged;
			}

			// renumber 1..n
			std::vector<int> renumber( count + 1, 0 );
			int next = 0;
			for ( int a = 1; a <= count; ++a )
			{
				const int root = findRoot( parent, a );
				if ( renumber[root] == 0 )
				{
					renumber[root] = ++next;
				}
			}
			for ( int& v : labels )
			{
				if ( v != 0 )
				{
					v = renumber[findRoot( parent, v )];
				}
			}
			count = next;
		}
		return merged;
	}

	// ------------------------------------------------------------------
	// Boundary tracing along cell edges. Every building cell side that faces
	// a non-building cell is a directed edge with the building on its left, so
	// outlines run counter-clockwise and courtyards clockwise. Where two cells
	// only touch at a corner the trace turns left, keeping them apart.
	// ------------------------------------------------------------------
	const int DX[4] = { 1, 0, -1, 0 }; // +x, +y, -x, -y
	const int DY[4] = { 0, 1, 0, -1 };

	inline int chooseTurn( int dir, unsigned char available )
	{
		const int left  = ( dir + 1 ) % 4;
		const int right = ( dir + 3 ) % 4;
		if ( available & ( 1 << left ) )  return left;
		if ( available & ( 1 << dir ) )   return dir;
		if ( available & ( 1 << right ) ) return right;
		return -1;
	}

	std::vector<Ring> traceLabel( const std::vector<int>& labels, int cols, int rows, int label,
	                              int x0, int y0, int x1, int y1,
	                              double originX, double originY, double cellSize )
	{
		const int w = x1 - x0 + 2; // vertices per row
		const int h = y1 - y0 + 2;
		std::vector<unsigned char> out( static_cast<size_t>( w ) * h, 0 );

		auto same = [&]( int x, int y ) -> bool
		{
			return x >= 0 && y >= 0 && x < cols && y < rows && labels[static_cast<size_t>( y ) * cols + x] == label;
		};
		auto vertex = [&]( int vx, int vy ) -> size_t
		{
			return static_cast<size_t>( vy - y0 ) * w + ( vx - x0 );
		};

		for ( int y = y0; y <= y1; ++y )
		{
			for ( int x = x0; x <= x1; ++x )
			{
				if ( !same( x, y ) )
				{
					continue;
				}
				if ( !same( x, y - 1 ) ) out[vertex( x, y )]         |= 1 << 0; // bottom, going +x
				if ( !same( x + 1, y ) ) out[vertex( x + 1, y )]     |= 1 << 1; // right, going +y
				if ( !same( x, y + 1 ) ) out[vertex( x + 1, y + 1 )] |= 1 << 2; // top, going -x
				if ( !same( x - 1, y ) ) out[vertex( x, y + 1 )]     |= 1 << 3; // left, going -y
			}
		}

		std::vector<Ring> rings;
		for ( size_t v = 0; v < out.size(); ++v )
		{
			while ( out[v] )
			{
				int firstDir = 0;
				while ( !( out[v] & ( 1 << firstDir ) ) )
				{
					++firstDir;
				}
				const int sx = static_cast<int>( v % w ) + x0;
				const int sy = static_cast<int>( v / w ) + y0;
				out[v] &= static_cast<unsigned char>( ~( 1 << firstDir ) );

				Ring ring;
				int  cx  = sx + DX[firstDir];
				int  cy  = sy + DY[firstDir];
				int  dir = firstDir;
				bool startIsCorner = true;
				const size_t guard = out.size() * 4 + 8;
				for ( size_t steps = 0; steps < guard; ++steps )
				{
					const size_t here = vertex( cx, cy );
					if ( cx == sx && cy == sy )
					{
						// back at the start: close if the first edge is the way on
						const int next = chooseTurn( dir, static_cast<unsigned char>( out[here] | ( 1 << firstDir ) ) );
						if ( next == firstDir )
						{
							startIsCorner = ( dir != firstDir );
							break;
						}
					}
					const int next = chooseTurn( dir, out[here] );
					if ( next < 0 )
					{
						break; // should not happen: every edge has a successor
					}
					if ( next != dir )
					{
						ring.push_back( { originX + cx * cellSize, originY + cy * cellSize } );
					}
					out[here] &= static_cast<unsigned char>( ~( 1 << next ) );
					dir = next;
					cx += DX[dir];
					cy += DY[dir];
				}
				if ( startIsCorner )
				{
					ring.insert( ring.begin(), Point{ originX + sx * cellSize, originY + sy * cellSize } );
				}
				if ( ring.size() >= 4 )
				{
					rings.push_back( std::move( ring ) );
				}
			}
		}
		return rings;
	}

	// ------------------------------------------------------------------
	// Simplification and squaring
	// ------------------------------------------------------------------
	double distanceToSegment( const Point& p, const Point& a, const Point& b )
	{
		const double vx = b.x - a.x;
		const double vy = b.y - a.y;
		const double len2 = vx * vx + vy * vy;
		double t = 0.0;
		if ( len2 > 0.0 )
		{
			t = std::max( 0.0, std::min( 1.0, ( ( p.x - a.x ) * vx + ( p.y - a.y ) * vy ) / len2 ) );
		}
		const double dx = p.x - ( a.x + t * vx );
		const double dy = p.y - ( a.y + t * vy );
		return std::sqrt( dx * dx + dy * dy );
	}

	void douglasPeucker( const Ring& pts, size_t first, size_t last, double tol, std::vector<unsigned char>& keep )
	{
		// iterative, so long outlines cannot overflow the stack
		std::vector<std::pair<size_t, size_t>> todo{ { first, last } };
		while ( !todo.empty() )
		{
			const auto range = todo.back();
			todo.pop_back();
			if ( range.second <= range.first + 1 )
			{
				continue;
			}
			double worst = -1.0;
			size_t index = range.first;
			for ( size_t i = range.first + 1; i < range.second; ++i )
			{
				const double d = distanceToSegment( pts[i], pts[range.first], pts[range.second] );
				if ( d > worst )
				{
					worst = d;
					index = i;
				}
			}
			if ( worst > tol )
			{
				keep[index] = 1;
				todo.push_back( { range.first, index } );
				todo.push_back( { index, range.second } );
			}
		}
	}

	//! Drops points where the outline carries straight on
	Ring removeCollinear( const Ring& ring, double tol )
	{
		if ( ring.size() < 4 )
		{
			return ring;
		}
		Ring current = ring;
		bool changed = true;
		while ( changed && current.size() > 3 )
		{
			changed = false;
			for ( size_t i = 0; i < current.size() && current.size() > 3; ++i )
			{
				const Point& a = current[( i + current.size() - 1 ) % current.size()];
				const Point& b = current[i];
				const Point& c = current[( i + 1 ) % current.size()];
				if ( distanceToSegment( b, a, c ) <= tol )
				{
					current.erase( current.begin() + static_cast<long>( i ) );
					changed = true;
					--i;
				}
			}
		}
		return current;
	}

	Ring simplifyRing( const Ring& ring, double tol )
	{
		const size_t n = ring.size();
		if ( n <= 4 )
		{
			return ring;
		}
		// split the loop at two far-apart points and simplify each half
		size_t a = 0;
		for ( size_t i = 1; i < n; ++i )
		{
			if ( ring[i].x < ring[a].x || ( ring[i].x == ring[a].x && ring[i].y < ring[a].y ) )
			{
				a = i;
			}
		}
		Ring rotated( ring.begin() + static_cast<long>( a ), ring.end() );
		rotated.insert( rotated.end(), ring.begin(), ring.begin() + static_cast<long>( a ) );

		size_t b = 0;
		double far = -1.0;
		for ( size_t i = 1; i < n; ++i )
		{
			const double dx = rotated[i].x - rotated[0].x;
			const double dy = rotated[i].y - rotated[0].y;
			if ( dx * dx + dy * dy > far )
			{
				far = dx * dx + dy * dy;
				b = i;
			}
		}
		Ring closed = rotated;
		closed.push_back( rotated[0] );
		std::vector<unsigned char> keep( closed.size(), 0 );
		keep[0] = keep[b] = keep[closed.size() - 1] = 1;
		douglasPeucker( closed, 0, b, tol, keep );
		douglasPeucker( closed, b, closed.size() - 1, tol, keep );

		Ring result;
		for ( size_t i = 0; i + 1 < closed.size(); ++i )
		{
			if ( keep[i] )
			{
				result.push_back( closed[i] );
			}
		}
		result = removeCollinear( result, tol * 0.25 );
		return result.size() >= 3 ? result : ring;
	}

	double ringLength( const Ring& ring )
	{
		double length = 0.0;
		for ( size_t i = 0; i < ring.size(); ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % ring.size()];
			length += std::hypot( b.x - a.x, b.y - a.y );
		}
		return length;
	}

	//! Main direction of an outline in radians, in [0, pi/2): long edges vote most
	double mainDirection( const Ring& ring )
	{
		double c = 0.0;
		double s = 0.0;
		for ( size_t i = 0; i < ring.size(); ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % ring.size()];
			const double dx = b.x - a.x;
			const double dy = b.y - a.y;
			const double len2 = dx * dx + dy * dy;
			const double angle = std::atan2( dy, dx );
			c += len2 * std::cos( 4.0 * angle );
			s += len2 * std::sin( 4.0 * angle );
		}
		double theta = std::atan2( s, c ) / 4.0;
		while ( theta < 0.0 )        theta += PI / 2.0;
		while ( theta >= PI / 2.0 )  theta -= PI / 2.0;
		return theta;
	}

	bool segmentsCross( const Point& a, const Point& b, const Point& c, const Point& d )
	{
		auto orient = []( const Point& p, const Point& q, const Point& r )
		{
			const double v = ( q.x - p.x ) * ( r.y - p.y ) - ( q.y - p.y ) * ( r.x - p.x );
			return ( v > 1e-12 ) - ( v < -1e-12 );
		};
		const int o1 = orient( a, b, c );
		const int o2 = orient( a, b, d );
		const int o3 = orient( c, d, a );
		const int o4 = orient( c, d, b );
		return o1 * o2 < 0 && o3 * o4 < 0;
	}

	bool selfIntersects( const Ring& ring )
	{
		const size_t n = ring.size();
		for ( size_t i = 0; i < n; ++i )
		{
			for ( size_t j = i + 2; j < n; ++j )
			{
				if ( i == 0 && j == n - 1 )
				{
					continue; // neighbours through the closing edge
				}
				if ( segmentsCross( ring[i], ring[( i + 1 ) % n], ring[j], ring[( j + 1 ) % n] ) )
				{
					return true;
				}
			}
		}
		return false;
	}

	double distanceToRing( const Point& p, const Ring& ring )
	{
		double best = std::numeric_limits<double>::max();
		for ( size_t i = 0; i < ring.size(); ++i )
		{
			best = std::min( best, distanceToSegment( p, ring[i], ring[( i + 1 ) % ring.size()] ) );
		}
		return best;
	}

	//! Snaps edges close to the main directions and rebuilds the corners.
	//! Returns false (leaving 'ring' alone) when the result would not be faithful.
	bool squareRing( Ring& ring, double theta, double tolRad, double maxShift, double minJog, double minSlant )
	{
		const size_t n = ring.size();
		if ( n < 4 )
		{
			return false;
		}

		struct Line
		{
			double px, py;   // a point on the line
			double ux, uy;   // unit direction
			double length;
			bool   snapped;
		};

		std::vector<Line> lines;
		lines.reserve( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % n];
			const double dx = b.x - a.x;
			const double dy = b.y - a.y;
			const double length = std::hypot( dx, dy );
			if ( length <= 0.0 )
			{
				continue;
			}
			double angle = std::atan2( dy, dx );
			double diff  = std::remainder( angle - theta, PI / 2.0 ); // in [-pi/4, pi/4]
			Line line{ ( a.x + b.x ) / 2.0, ( a.y + b.y ) / 2.0, dx / length, dy / length, length, false };
			if ( std::fabs( diff ) <= tolRad )
			{
				angle -= diff;
				line.ux = std::cos( angle );
				line.uy = std::sin( angle );
				line.snapped = true;
			}
			lines.push_back( line );
		}

		const double parallel = std::sin( 3.0 * PI / 180.0 );
		auto isParallel = [&]( const Line& a, const Line& b )
		{
			return std::fabs( a.ux * b.uy - a.uy * b.ux ) <= parallel;
		};

		// neighbouring edges that are now parallel become one edge
		auto mergeParallel = [&]()
		{
			bool any    = false;
			bool merged = true;
			while ( merged && lines.size() >= 3 )
			{
				merged = false;
				for ( size_t i = 0; i < lines.size() && lines.size() >= 3; ++i )
				{
					const size_t j = ( i + 1 ) % lines.size();
					const Line& a = lines[i];
					const Line& b = lines[j];
					if ( !isParallel( a, b ) )
					{
						continue;
					}
					const double total = a.length + b.length;
					const double dot   = a.ux * b.ux + a.uy * b.uy;
					Line joined;
					joined.px = ( a.px * a.length + b.px * b.length ) / total;
					joined.py = ( a.py * a.length + b.py * b.length ) / total;
					if ( dot >= 0.0 || a.length >= b.length )
					{
						joined.ux = a.ux; joined.uy = a.uy;
					}
					else
					{
						joined.ux = b.ux; joined.uy = b.uy;
					}
					joined.length  = total;
					joined.snapped = a.snapped || b.snapped;
					lines[i] = joined;
					lines.erase( lines.begin() + static_cast<long>( j ) );
					merged = any = true;
					break;
				}
			}
			return any;
		};

		// short edges that are not on a main direction are staircase left-overs, and a
		// short edge between two parallel ones is a jog: drop them, shortest first
		auto dropShortEdge = [&]()
		{
			if ( lines.size() <= 4 )
			{
				return false;
			}
			size_t victim = lines.size();
			double shortest = std::numeric_limits<double>::max();
			for ( size_t i = 0; i < lines.size(); ++i )
			{
				const Line& previous = lines[( i + lines.size() - 1 ) % lines.size()];
				const Line& next     = lines[( i + 1 ) % lines.size()];
				const bool  jog      = lines[i].snapped && isParallel( previous, next );
				const double limit   = !lines[i].snapped ? minSlant : ( jog ? minJog : 0.0 );
				if ( lines[i].length < limit && lines[i].length < shortest )
				{
					shortest = lines[i].length;
					victim   = i;
				}
			}
			if ( victim == lines.size() )
			{
				return false;
			}
			lines.erase( lines.begin() + static_cast<long>( victim ) );
			return true;
		};

		mergeParallel();
		while ( lines.size() >= 3 && dropShortEdge() )
		{
			mergeParallel();
		}
		if ( lines.size() < 3 )
		{
			return false;
		}

		Ring squared;
		squared.reserve( lines.size() );
		for ( size_t i = 0; i < lines.size(); ++i )
		{
			const Line& a = lines[( i + lines.size() - 1 ) % lines.size()];
			const Line& b = lines[i];
			const double cross = a.ux * b.uy - a.uy * b.ux;
			if ( std::fabs( cross ) < 1e-9 )
			{
				return false;
			}
			const double t = ( ( b.px - a.px ) * b.uy - ( b.py - a.py ) * b.ux ) / cross;
			squared.push_back( { a.px + t * a.ux, a.py + t * a.uy } );
		}

		// faithful? same area, no crossing edges, corners close to the traced outline
		const double before = SignedArea( ring );
		const double after  = SignedArea( squared );
		if ( before == 0.0 || after / before < 0.9 || after / before > 1.1 )
		{
			return false;
		}
		if ( selfIntersects( squared ) )
		{
			return false;
		}
		for ( const Point& p : squared )
		{
			if ( distanceToRing( p, ring ) > maxShift )
			{
				return false;
			}
		}
		ring = squared;
		return true;
	}

	// ------------------------------------------------------------------
	// Regular outlines: the building's cells on a coarse grid turned to its
	// own main direction. Bumps and ragged edges smaller than a grid step
	// vanish, every corner comes out square, and staircases along the
	// building's diagonal become 45 degree chamfers.
	// ------------------------------------------------------------------

	//! Edges snapped to 0 and 90 degrees (relative to theta) within tolRad, and to 45 degrees
	//! within tol45Rad, then rebuilt from the intersections of consecutive edges. Edges at other
	//! angles are kept. Returns false when a corner cannot be built (parallel neighbours after snapping).
	bool snapEdges( Ring& ring, double theta, double tolRad, double tol45Rad )
	{
		const size_t n = ring.size();
		if ( n < 3 )
		{
			return false;
		}
		struct Line { double px, py, ux, uy; };
		std::vector<Line> lines;
		lines.reserve( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % n];
			const double dx = b.x - a.x, dy = b.y - a.y;
			const double length = std::hypot( dx, dy );
			if ( length <= 0.0 ) continue;
			double angle = std::atan2( dy, dx );
			const double diff90 = std::remainder( angle - theta, PI / 2.0 ); // to the nearest multiple of 90 degrees
			const double diff45 = std::remainder( angle - theta, PI / 4.0 ); // to the nearest multiple of 45 degrees
			if ( std::fabs( diff90 ) <= tolRad )        angle -= diff90;
			else if ( std::fabs( diff45 ) <= tol45Rad ) angle -= diff45;
			lines.push_back( { ( a.x + b.x ) / 2.0, ( a.y + b.y ) / 2.0, std::cos( angle ), std::sin( angle ) } );
		}
		// consecutive edges that became parallel: keep the longer, drop the other
		for ( size_t pass = 0; pass < lines.size() && lines.size() > 3; )
		{
			bool merged = false;
			for ( size_t i = 0; i < lines.size() && lines.size() > 3; ++i )
			{
				const size_t j = ( i + 1 ) % lines.size();
				if ( std::fabs( lines[i].ux * lines[j].uy - lines[i].uy * lines[j].ux ) < 1e-6 )
				{
					lines.erase( lines.begin() + static_cast<long>( j ) );
					merged = true;
					break;
				}
			}
			if ( !merged ) break;
			++pass;
		}
		if ( lines.size() < 3 )
		{
			return false;
		}
		Ring result;
		result.reserve( lines.size() );
		for ( size_t i = 0; i < lines.size(); ++i )
		{
			const Line& a = lines[( i + lines.size() - 1 ) % lines.size()];
			const Line& b = lines[i];
			const double cross = a.ux * b.uy - a.uy * b.ux;
			if ( std::fabs( cross ) < 1e-6 )
			{
				return false;
			}
			const double t = ( ( b.px - a.px ) * b.uy - ( b.py - a.py ) * b.ux ) / cross;
			result.push_back( { a.px + t * a.ux, a.py + t * a.uy } );
		}
		ring = result;
		return true;
	}

	//! The rings (outer first, counter-clockwise; holes clockwise) of one building, regularised.
	//! 'step' is the coarse grid step in grid units (about a metre). Empty when it fails.
	//! 'aligned': the coarse cells counted by area and the grid slid onto the building's edges (see below); else each
	//! coarse cell counts the fine cells whose centres fall in it, the grid a cell and a half off the building
	std::vector<Ring> regularize( const std::vector<int>& labels, int cols, int label,
	                              int x0, int y0, int x1, int y1, double originX, double originY, double cs,
	                              double theta, double step, double metre, double minHoleArea, bool aligned )
	{
		const double ct = std::cos( theta ), st = std::sin( theta );
		// the building's cell centres in its own frame (u along theta, v across)
		double u0 = std::numeric_limits<double>::max(), v0 = u0, u1 = -u0, v1 = -u0;
		std::vector<std::pair<double, double>> centres;
		for ( int y = y0; y <= y1; ++y )
		{
			for ( int x = x0; x <= x1; ++x )
			{
				if ( labels[static_cast<size_t>( y ) * cols + x] != label ) continue;
				const double wx = originX + ( x + 0.5 ) * cs, wy = originY + ( y + 0.5 ) * cs;
				const double u = wx * ct + wy * st, v = -wx * st + wy * ct;
				centres.emplace_back( u, v );
				u0 = std::min( u0, u ); u1 = std::max( u1, u );
				v0 = std::min( v0, v ); v1 = std::max( v1, v );
			}
		}
		if ( centres.empty() )
		{
			return {};
		}
		std::vector<unsigned char> coarse;
		double gu0 = 0.0, gv0 = 0.0;
		int    gw = 0, gh = 0;
		if ( !aligned )
		{
			// coarse grid, one cell of margin around
			gu0 = u0 - 1.5 * step;
			gv0 = v0 - 1.5 * step;
			gw  = static_cast<int>( ( u1 - gu0 ) / step ) + 3;
			gh  = static_cast<int>( ( v1 - gv0 ) / step ) + 3;
			if ( static_cast<double>( gw ) * gh > 4.0e6 )
			{
				return {};
			}
			std::vector<double> covered( static_cast<size_t>( gw ) * gh, 0.0 );
			const double cellArea = cs * cs;
			for ( const auto& c : centres )
			{
				const int gx = static_cast<int>( ( c.first - gu0 ) / step );
				const int gy = static_cast<int>( ( c.second - gv0 ) / step );
				if ( gx >= 0 && gy >= 0 && gx < gw && gy < gh ) covered[static_cast<size_t>( gy ) * gw + gx] += cellArea;
			}
			coarse.assign( covered.size(), 0 );
			for ( size_t i = 0; i < covered.size(); ++i )
			{
				coarse[i] = ( covered[i] >= 0.5 * step * step ) ? 1 : 0;
			}
		}
		else
		{
			// coarse grid, with margin around
			gw = static_cast<int>( ( u1 - u0 ) / step ) + 5;
			gh = static_cast<int>( ( v1 - v0 ) / step ) + 5;
			if ( static_cast<double>( gw ) * gh > 4.0e6 )
			{
				return {};
			}
			// each coarse cell taken when its area is half covered - by area, each cell in 4 x 4 parts: counted by their
			// centres, the 0.4 m cells fell 4, 6 or 9 to a metre, and the pattern, not the roof, decided whether a cell on the
			// edge was half covered (a 30 x 18 m test building grew a 13 m stub on one side, an L two tabs). And the grid slid,
			// by tenths of a step, to where the fewest cells are half covered: the building's edges on the grid's lines, not
			// through the middle of its cells
			const int    tenths = std::max( 2, std::min( 10, static_cast<int>( std::sqrt( 4.0e6 / ( static_cast<double>( gw ) * gh ) ) ) ) );
			const double fine   = step / tenths;
			const double fu0 = std::floor( u0 / step ) * step - 2.0 * step, fv0 = std::floor( v0 / step ) * step - 2.0 * step;
			const int    fw = ( gw + 1 ) * tenths, fh = ( gh + 1 ) * tenths;
			std::vector<double> area( static_cast<size_t>( fw + 1 ) * ( fh + 1 ), 0.0 ); // summed from the corner (an integral image)
			{
				const double part = cs * cs / 16.0;
				for ( int y = y0; y <= y1; ++y )
				{
					for ( int x = x0; x <= x1; ++x )
					{
						if ( labels[static_cast<size_t>( y ) * cols + x] != label ) continue;
						for ( int i = 0; i < 4; ++i )
						{
							for ( int j = 0; j < 4; ++j )
							{
								const double wx = originX + ( x + ( i + 0.5 ) / 4.0 ) * cs, wy = originY + ( y + ( j + 0.5 ) / 4.0 ) * cs;
								const int    fx = static_cast<int>( ( wx * ct + wy * st - fu0 ) / fine ), fy = static_cast<int>( ( -wx * st + wy * ct - fv0 ) / fine );
								if ( fx >= 0 && fy >= 0 && fx < fw && fy < fh ) area[static_cast<size_t>( fy + 1 ) * ( fw + 1 ) + fx + 1] += part;
							}
						}
					}
				}
				for ( int fy = 1; fy <= fh; ++fy )
					for ( int fx = 1; fx <= fw; ++fx )
						area[static_cast<size_t>( fy ) * ( fw + 1 ) + fx] += area[static_cast<size_t>( fy - 1 ) * ( fw + 1 ) + fx] + area[static_cast<size_t>( fy ) * ( fw + 1 ) + fx - 1]
						                                                    - area[static_cast<size_t>( fy - 1 ) * ( fw + 1 ) + fx - 1];
			}
			auto share = [&]( int a, int b, int gx, int gy )
			{
				const size_t xa = static_cast<size_t>( a + gx * tenths ), xb = xa + tenths, ya = static_cast<size_t>( b + gy * tenths ), yb = ya + tenths;
				const size_t w  = static_cast<size_t>( fw + 1 );
				return ( area[yb * w + xb] - area[ya * w + xb] - area[yb * w + xa] + area[ya * w + xa] ) / ( step * step );
			};
			int    bestA = 0, bestB = 0;
			double fewest = std::numeric_limits<double>::max();
			for ( int a = 0; a < tenths; ++a )
			{
				for ( int b = 0; b < tenths; ++b )
				{
					double halfCovered = 0.0;
					for ( int gy = 0; gy < gh && halfCovered < fewest; ++gy )
						for ( int gx = 0; gx < gw; ++gx )
						{
							const double s = share( a, b, gx, gy );
							halfCovered += std::max( 0.0, std::min( s, 1.0 - s ) );
						}
					if ( halfCovered < fewest )
					{
						fewest = halfCovered;
						bestA  = a;
						bestB  = b;
					}
				}
			}
			gu0 = fu0 + bestA * fine;
			gv0 = fv0 + bestB * fine;
			coarse.assign( static_cast<size_t>( gw ) * gh, 0 );
			for ( int gy = 0; gy < gh; ++gy )
				for ( int gx = 0; gx < gw; ++gx )
					coarse[static_cast<size_t>( gy ) * gw + gx] = share( bestA, bestB, gx, gy ) >= 0.5 ? 1 : 0;
		}
		// one-cell bumps and notches go
		erode( coarse, gw, gh ); dilate( coarse, gw, gh );
		dilate( coarse, gw, gh ); erode( coarse, gw, gh );
		// bumps up to two cells wide go too (a tree against the wall, a porch roof), unless what
		// goes is big enough to be a wing of the building
		{
			std::vector<unsigned char> opened( coarse );
			for ( int i = 0; i < 2; ++i ) erode( opened, gw, gh );
			for ( int i = 0; i < 2; ++i ) dilate( opened, gw, gh );
			std::vector<unsigned char> removed( coarse.size(), 0 );
			for ( size_t i = 0; i < coarse.size(); ++i ) removed[i] = ( coarse[i] && !opened[i] ) ? 1 : 0;
			std::vector<int> bits;
			const int bitCount = labelParts( removed, gw, gh, []( size_t, size_t ) { return true; }, bits );
			if ( bitCount > 0 )
			{
				std::vector<size_t> bitSize( bitCount + 1, 0 );
				for ( int b : bits ) if ( b ) ++bitSize[b];
				const size_t wingCells = static_cast<size_t>( std::ceil( 30.0 * metre * metre / ( step * step ) ) ); // 30 m2
				for ( size_t i = 0; i < coarse.size(); ++i )
				{
					if ( removed[i] && bitSize[bits[i]] < wingCells ) coarse[i] = 0;
				}
			}
		}
		// steps of one cell are jogs of the grid, not of the building: they go; two cells stay
		const double tolK = 1.1;
		// the largest part only
		std::vector<int> parts;
		const int partCount = labelParts( coarse, gw, gh, []( size_t, size_t ) { return true; }, parts );
		if ( partCount == 0 )
		{
			return {};
		}
		std::vector<size_t> sizes( partCount + 1, 0 );
		for ( int p : parts ) if ( p ) ++sizes[p];
		const int largest = static_cast<int>( std::max_element( sizes.begin() + 1, sizes.end() ) - sizes.begin() );
		std::vector<Ring> rings = traceLabel( parts, gw, gh, largest, 0, 0, gw - 1, gh - 1, gu0, gv0, step );
		if ( rings.empty() )
		{
			return {};
		}
		// outer ring first
		size_t outer = 0;
		double best  = -1.0;
		for ( size_t i = 0; i < rings.size(); ++i )
		{
			const double a = SignedArea( rings[i] );
			if ( a > best ) { best = a; outer = i; }
		}
		std::swap( rings[0], rings[outer] );
		std::vector<Ring> result;
		for ( size_t i = 0; i < rings.size(); ++i )
		{
			if ( i > 0 && -SignedArea( rings[i] ) < minHoleArea ) continue;
			// staircases (the building's diagonals and slanted walls) become straight lines,
			// steps of a whole grid cell stay as jogs
			Ring ring = simplifyRing( removeCollinear( rings[i], step * 0.01 ), tolK * step );
			if ( ring.size() < 3 ) continue;
			if ( snapEdges( ring, 0.0, 20.0 * PI / 180.0, 12.0 * PI / 180.0 ) )
			{
				ring = removeCollinear( ring, step * 0.01 ); // corners that fell together
			}
			if ( ring.size() < 3 || selfIntersects( ring ) )
			{
				ring = removeCollinear( rings[i], step * 0.01 ); // the plain grid outline then
			}
			// back to the world
			for ( Point& p : ring )
			{
				const double u = p.x, v = p.y;
				p.x = u * ct - v * st;
				p.y = u * st + v * ct;
			}
			result.push_back( ring );
		}
		return result;
	}

	// ------------------------------------------------------------------
	// Straight and smooth lines from the cell steps
	// ------------------------------------------------------------------

	//! The ring through the middle of every cell side on the outline. Along a
	//! staircase these middles sit on one straight line, so the steps disappear.
	Ring midpointRing( const Ring& ring, double cellSize )
	{
		Ring result;
		const size_t n = ring.size();
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % n];
			const double length = std::hypot( b.x - a.x, b.y - a.y );
			const int    pieces = std::max( 1, static_cast<int>( std::lround( length / cellSize ) ) );
			for ( int k = 0; k < pieces; ++k )
			{
				const double t = ( k + 0.5 ) / pieces;
				result.push_back( { a.x + t * ( b.x - a.x ), a.y + t * ( b.y - a.y ) } );
			}
		}
		return result.size() >= 3 ? result : ring;
	}

	//! Irons out ragged edges without shrinking the shape (Taubin smoothing): each
	//! round moves every point towards the average of its neighbours along the
	//! outline (two on each side), then pushes it back out a little, so zigzags
	//! disappear but straight sides stay where they are. The points must be evenly
	//! spaced, as midpointRing makes them.
	Ring smoothRing( const Ring& ring, int rounds )
	{
		const size_t n = ring.size();
		if ( n < 8 || rounds <= 0 )
		{
			return ring;
		}
		Ring current = ring;
		Ring next( n );
		auto step = [&]( double factor )
		{
			for ( size_t i = 0; i < n; ++i )
			{
				double x = 0.0, y = 0.0;
				for ( size_t k : { n - 2, n - 1, size_t( 1 ), size_t( 2 ) } )
				{
					const Point& q = current[( i + k ) % n];
					x += q.x;
					y += q.y;
				}
				const Point& p = current[i];
				next[i] = { p.x + factor * ( x / 4.0 - p.x ), p.y + factor * ( y / 4.0 - p.y ) };
			}
			current.swap( next );
		};
		for ( int r = 0; r < rounds; ++r )
		{
			step( 0.5 );   // smooth
			step( -0.53 ); // and grow back
		}
		return current;
	}

	//! Corner cutting (Chaikin), with each cut limited to 'radius' so long straight
	//! walls stay straight and only the corners get rounded. Each pass halves the cut.
	Ring roundCorners( const Ring& ring, double radius, int passes )
	{
		Ring   current = ring;
		double cut     = radius;
		for ( int p = 0; p < passes && current.size() >= 3; ++p, cut *= 0.5 )
		{
			Ring next;
			next.reserve( current.size() * 2 );
			for ( size_t i = 0; i < current.size(); ++i )
			{
				const Point& a = current[i];
				const Point& b = current[( i + 1 ) % current.size()];
				const double length = std::hypot( b.x - a.x, b.y - a.y );
				if ( length <= 0.0 )
				{
					continue;
				}
				const double t = std::min( 0.25, cut / length );
				next.push_back( { a.x + t * ( b.x - a.x ), a.y + t * ( b.y - a.y ) } );
				next.push_back( { b.x - t * ( b.x - a.x ), b.y - t * ( b.y - a.y ) } );
			}
			current.swap( next );
		}
		return current;
	}

	//! Smallest rectangle (any angle) around the ring, counter-clockwise. Returns its area.
	//! Convex hull of the ring's points (monotone chain), counter-clockwise
	Ring convexHull( const Ring& ring )
	{
		std::vector<Point> pts( ring.begin(), ring.end() );
		std::sort( pts.begin(), pts.end(), []( const Point& a, const Point& b ) { return a.x < b.x || ( a.x == b.x && a.y < b.y ); } );
		auto cross = []( const Point& o, const Point& a, const Point& b ) { return ( a.x - o.x ) * ( b.y - o.y ) - ( a.y - o.y ) * ( b.x - o.x ); };
		std::vector<Point> hull( 2 * pts.size() );
		size_t k = 0;
		for ( size_t i = 0; i < pts.size(); ++i )
		{
			while ( k >= 2 && cross( hull[k - 2], hull[k - 1], pts[i] ) <= 0 ) --k;
			hull[k++] = pts[i];
		}
		for ( size_t i = pts.size() - 1, t = k + 1; i > 0; --i )
		{
			while ( k >= t && cross( hull[k - 2], hull[k - 1], pts[i - 1] ) <= 0 ) --k;
			hull[k++] = pts[i - 1];
		}
		hull.resize( k > 1 ? k - 1 : k );
		return hull;
	}

	double minimumRectangle( const Ring& ring, Ring& rectangle, double& lengthOut, double& widthOut )
	{
		// convex hull (monotone chain)
		std::vector<Point> pts( ring.begin(), ring.end() );
		std::sort( pts.begin(), pts.end(), []( const Point& a, const Point& b ) { return a.x < b.x || ( a.x == b.x && a.y < b.y ); } );
		auto cross = []( const Point& o, const Point& a, const Point& b ) { return ( a.x - o.x ) * ( b.y - o.y ) - ( a.y - o.y ) * ( b.x - o.x ); };
		std::vector<Point> hull( 2 * pts.size() );
		size_t k = 0;
		for ( size_t i = 0; i < pts.size(); ++i )
		{
			while ( k >= 2 && cross( hull[k - 2], hull[k - 1], pts[i] ) <= 0 ) --k;
			hull[k++] = pts[i];
		}
		for ( size_t i = pts.size() - 1, t = k + 1; i > 0; --i )
		{
			while ( k >= t && cross( hull[k - 2], hull[k - 1], pts[i - 1] ) <= 0 ) --k;
			hull[k++] = pts[i - 1];
		}
		hull.resize( k > 1 ? k - 1 : k );
		if ( hull.size() < 3 )
		{
			return 0.0;
		}

		// the best rectangle has one side along a hull edge
		double best = std::numeric_limits<double>::max();
		for ( size_t i = 0; i < hull.size(); ++i )
		{
			const Point& a = hull[i];
			const Point& b = hull[( i + 1 ) % hull.size()];
			const double len = std::hypot( b.x - a.x, b.y - a.y );
			if ( len <= 0.0 ) continue;
			const double ux = ( b.x - a.x ) / len, uy = ( b.y - a.y ) / len;
			double minU = std::numeric_limits<double>::max(), maxU = -minU, minV = minU, maxV = -minU;
			for ( const Point& p : hull )
			{
				const double u = p.x * ux + p.y * uy;
				const double v = -p.x * uy + p.y * ux;
				minU = std::min( minU, u ); maxU = std::max( maxU, u );
				minV = std::min( minV, v ); maxV = std::max( maxV, v );
			}
			const double area = ( maxU - minU ) * ( maxV - minV );
			if ( area < best )
			{
				best = area;
				auto at = [&]( double u, double v ) { return Point{ u * ux - v * uy, u * uy + v * ux }; };
				rectangle = { at( minU, minV ), at( maxU, minV ), at( maxU, maxV ), at( minU, maxV ) }; // counter-clockwise
				lengthOut = std::max( maxU - minU, maxV - minV );
				widthOut  = std::min( maxU - minU, maxV - minV );
			}
		}
		return best;
	}

	//! How much squaring may change a building's area (a share of it): 30% for a small house - its traced edge is ragged
	//! where the points are sparse - down to 10% from 1,000 m2: on a big building that much is a whole wing
	double squaringTolerance( double rawArea, double metre )
	{
		const double m2 = rawArea / std::max( 1e-12, metre * metre );
		return std::max( 0.10, std::min( 0.30, 0.30 - 0.20 * std::log10( std::max( 1.0, m2 / 100.0 ) ) ) );
	}

	//! How far one outline is from another (the traced one): the area inside one of them but not the other, as a share of
	//! the traced one's area (0: the same shape), on cells of 'cell'. Area alone missed it: an eight-pointed star squared
	//! into an octagon - every point cut off, every notch filled - kept its area within 2.5%
	double ringMismatch( const Ring& traced, const Ring& other, double cell )
	{
		if ( traced.size() < 3 || other.size() < 3 || cell <= 0.0 ) return 1.0;
		double x0 = DBL_MAX, y0 = DBL_MAX, x1 = -DBL_MAX, y1 = -DBL_MAX;
		for ( const Ring* r : { &traced, &other } )
			for ( const Point& p : *r ) { x0 = std::min( x0, p.x ); y0 = std::min( y0, p.y ); x1 = std::max( x1, p.x ); y1 = std::max( y1, p.y ); }
		// (at most about 4 million cells: coarser on a huge outline)
		const double c = std::max( cell, std::sqrt( ( x1 - x0 ) * ( y1 - y0 ) / 4.0e6 ) );
		const int cols = static_cast<int>( ( x1 - x0 ) / c ) + 1, rows = static_cast<int>( ( y1 - y0 ) / c ) + 1;
		std::vector<double> ca, cb;
		auto crossings = []( const Ring& r, double wy, std::vector<double>& out )
		{
			out.clear();
			for ( size_t i = 0; i < r.size(); ++i )
			{
				const Point& a = r[i];
				const Point& b = r[( i + 1 ) % r.size()];
				if ( ( a.y <= wy ) != ( b.y <= wy ) ) out.push_back( a.x + ( wy - a.y ) * ( b.x - a.x ) / ( b.y - a.y ) );
			}
			std::sort( out.begin(), out.end() );
		};
		size_t inTraced = 0, differ = 0;
		for ( int y = 0; y < rows; ++y )
		{
			const double wy = y0 + ( y + 0.5 ) * c;
			crossings( traced, wy, ca );
			crossings( other, wy, cb );
			size_t ka = 0, kb = 0;
			for ( int x = 0; x < cols; ++x )
			{
				const double wx = x0 + ( x + 0.5 ) * c;
				while ( ka < ca.size() && ca[ka] < wx ) ++ka;
				while ( kb < cb.size() && cb[kb] < wx ) ++kb;
				const bool a = ( ka % 2 ) == 1, b = ( kb % 2 ) == 1;
				inTraced += a ? 1 : 0;
				differ   += ( a != b ) ? 1 : 0;
			}
		}
		return inTraced ? double( differ ) / double( inTraced ) : 1.0;
	}

	//! The walls an outline does not follow: of the long straight runs of 'runs' (the traced edge in straight runs; those
	//! of 3 m or more - 'shortest' metres), the share by length along whose middle no side of 'outline' runs within 'near'
	//! and 15 degrees. With a direction 'theta', only the runs square to it or at 45 degrees (within 8) count: those a
	//! squared outline can draw
	double lostWalls( const Ring& runs, const Ring& outline, double metre, double near, double theta = std::numeric_limits<double>::quiet_NaN(),
	                  double shortest = 3.0 )
	{
		const size_t n = runs.size(), m = outline.size();
		if ( n < 3 || m < 3 ) return 0.0;
		const double sin15 = std::sin( 15.0 * PI / 180.0 );
		double total = 0.0, lost = 0.0;
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& A = runs[i];
			const Point& B = runs[( i + 1 ) % n];
			const double L = std::hypot( B.x - A.x, B.y - A.y );
			if ( L < shortest * metre ) continue;
			if ( std::isfinite( theta ) && std::fabs( std::remainder( std::atan2( B.y - A.y, B.x - A.x ) - theta, PI / 4.0 ) ) > 8.0 * PI / 180.0 ) continue;
			total += L;
			int followed = 0;
			for ( double t : { 0.2, 0.35, 0.5, 0.65, 0.8 } )
			{
				const Point P{ A.x + t * ( B.x - A.x ), A.y + t * ( B.y - A.y ) };
				double best = std::numeric_limits<double>::max();
				size_t side = 0;
				for ( size_t j = 0; j < m; ++j )
				{
					const double d = distanceToSegment( P, outline[j], outline[( j + 1 ) % m] );
					if ( d < best ) { best = d; side = j; }
				}
				const Point& C = outline[side];
				const Point& D = outline[( side + 1 ) % m];
				const double l2 = std::hypot( D.x - C.x, D.y - C.y );
				if ( l2 <= 0.0 ) continue;
				const double cross = std::fabs( ( B.x - A.x ) * ( D.y - C.y ) - ( B.y - A.y ) * ( D.x - C.x ) ) / ( L * l2 );
				if ( best <= near && cross <= sin15 ) ++followed;
			}
			if ( followed < 3 ) lost += L;
		}
		return total > 0.0 ? lost / total : 0.0;
	}

	//! Squaring changed the building's shape: the squared outline is further from the traced edge than the building's size
	//! allows, and it does not follow the building's walls - a third or more (by length) of the long straight runs of its
	//! own outline (the traced edge in straight runs) that a squared outline could have drawn (square to the building or
	//! at 45 degrees) have no squared side along them. The eight-pointed star squared into an octagon loses every wall
	//! (each at 45 degrees to the side cutting its point off). A ragged edge squared through the grid is as far from its
	//! traced edge (Sample-Layout's 1,186 m2 block: 13%) and its bumps' slanted sides go, as they should, but its walls
	//! stay - judged on the distance alone, that block lost its squared corners
	bool shapeChanged( const Ring& traced, const Ring& squared, const Ring& own, double cell, double tolerance, double metre, double theta )
	{
		const double squaredOff = ringMismatch( traced, squared, cell );
		if ( squaredOff <= tolerance ) return false;
		if ( own.size() < 3 || squared.size() < 3 ) return true;
		// (the squared sides are where the grid put them: up to a metre off the roof's edge, until it is fitted to it)
		// (Sample-Layout's 1,186 and 2,149 m2 blocks: 0.29 and 0.24 lost - their bumps' sides at 45 degrees go, as they
		// should; the star: all of them)
		return lostWalls( own, squared, metre, std::max( 1.0 * metre, 2.0 * cell ), theta ) >= 0.34;
	}

	//! True when every corner of the ring is a right angle (within toleranceDeg)
	//! Every corner is a right angle; with 'chamfers', 45 degree corners (a cut-off corner,
	//! a diagonal wall between two square ones) are allowed as well
	bool allRightAngles( const Ring& ring, double toleranceDeg, bool chamfers = false )
	{
		const size_t n = ring.size();
		if ( n < 4 )
		{
			return false;
		}
		const double tolerance = toleranceDeg * PI / 180.0;
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& p = ring[( i + n - 1 ) % n];
			const Point& q = ring[i];
			const Point& r = ring[( i + 1 ) % n];
			const double a1 = std::atan2( p.y - q.y, p.x - q.x );
			const double a2 = std::atan2( r.y - q.y, r.x - q.x );
			const double turn = std::fabs( std::remainder( a1 - a2, PI ) ); // 90 or 270 degrees give pi/2
			if ( std::fabs( turn - PI / 2.0 ) <= tolerance )
			{
				continue;
			}
			if ( chamfers && std::fabs( turn - PI / 4.0 ) <= tolerance )
			{
				continue; // 45 or 135 degrees
			}
			return false;
		}
		return true;
	}

	//! Share of the outline's length that runs along the two directions theta and theta + 90
	double rectilinearShare( const Ring& ring, double theta, double tolRad )
	{
		double along = 0.0;
		double total = 0.0;
		for ( size_t i = 0; i < ring.size(); ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % ring.size()];
			const double length = std::hypot( b.x - a.x, b.y - a.y );
			total += length;
			if ( std::fabs( std::remainder( std::atan2( b.y - a.y, b.x - a.x ) - theta, PI / 2.0 ) ) <= tolRad )
			{
				along += length;
			}
		}
		return total > 0.0 ? along / total : 0.0;
	}
}

// ----------------------------------------------------------------------
// Public functions
// ----------------------------------------------------------------------
double SignedArea( const Ring& ring )
{
	double twice = 0.0;
	for ( size_t i = 0; i < ring.size(); ++i )
	{
		const Point& a = ring[i];
		const Point& b = ring[( i + 1 ) % ring.size()];
		twice += a.x * b.y - b.x * a.y;
	}
	return twice / 2.0;
}

bool BoundingRectangle( const Ring& ring, Ring& rectangle )
{
	rectangle.clear();
	if ( ring.size() < 3 )
	{
		return false;
	}
	double length = 0.0, width = 0.0;
	Ring   rect;
	if ( minimumRectangle( ring, rect, length, width ) <= 0.0 || rect.size() != 4 )
	{
		return false;
	}
	// start on a long side
	const double side0 = std::hypot( rect[1].x - rect[0].x, rect[1].y - rect[0].y );
	const double side1 = std::hypot( rect[2].x - rect[1].x, rect[2].y - rect[1].y );
	if ( side1 > side0 )
	{
		rect = { rect[1], rect[2], rect[3], rect[0] };
	}
	rectangle = rect;
	return true;
}

size_t RectangulateSmall( std::vector<Building>& buildings, double unit, double maxArea, double minFill )
{
	const double metre = ( unit > 0.0 ) ? unit : 1.0;
	// every building's direction (mod 90 degrees, as a 4-theta vector) and centre
	struct Dir { double cx, cy, c4, s4, weight; };
	std::vector<Dir> dirs;
	dirs.reserve( buildings.size() );
	for ( const Building& b : buildings )
	{
		Dir d{ 0, 0, 0, 0, 0 };
		if ( b.rightAngled && b.outer.size() >= 3 )
		{
			for ( const Point& p : b.outer ) { d.cx += p.x; d.cy += p.y; }
			d.cx /= b.outer.size(); d.cy /= b.outer.size();
			const double a = mainDirection( b.outer );
			d.weight = std::fabs( SignedArea( b.outer ) );
			d.c4 = std::cos( 4.0 * a ); d.s4 = std::sin( 4.0 * a );
		}
		dirs.push_back( d );
	}
	// the rectangle around a ring on a direction, and its area
	auto directed = [&]( const Ring& ring, double angle, Ring& rect ) -> double
	{
		const double c = std::cos( angle ), sn = std::sin( angle );
		double u0 = 1e300, u1 = -1e300, v0 = 1e300, v1 = -1e300;
		for ( const Point& p : ring )
		{
			const double u = p.x * c + p.y * sn, v = -p.x * sn + p.y * c;
			u0 = std::min( u0, u ); u1 = std::max( u1, u ); v0 = std::min( v0, v ); v1 = std::max( v1, v );
		}
		auto back = [&]( double u, double v ) { return Point{ u * c - v * sn, u * sn + v * c }; };
		rect = { back( u0, v0 ), back( u1, v0 ), back( u1, v1 ), back( u0, v1 ) };
		return ( u1 - u0 ) * ( v1 - v0 );
	};
	const double reach2 = ( 60.0 * metre ) * ( 60.0 * metre );
	size_t redrawn = 0;
	for ( size_t i = 0; i < buildings.size(); ++i )
	{
		Building& b = buildings[i];
		if ( !b.rightAngled || b.outer.size() < 5 ) continue;
		const double area = std::fabs( SignedArea( b.outer ) );
		if ( area <= 0.0 || area >= maxArea ) continue;
		// the way the buildings around run
		double c4 = 0.0, s4 = 0.0;
		for ( const Dir& d : dirs )
		{
			if ( d.weight <= 0.0 ) continue;
			const double dx = d.cx - dirs[i].cx, dy = d.cy - dirs[i].cy;
			if ( dx * dx + dy * dy > reach2 ) continue;
			c4 += d.weight * d.c4; s4 += d.weight * d.s4;
		}
		Ring street, own;
		const double streetArea = ( c4 != 0.0 || s4 != 0.0 ) ? directed( b.outer, std::atan2( s4, c4 ) / 4.0, street ) : 0.0;
		double ownArea = 0.0;
		if ( BoundingRectangle( b.outer, own ) && own.size() == 4 ) ownArea = std::fabs( SignedArea( own ) );
		const double streetFill = streetArea > 0.0 ? area / streetArea : 0.0;
		const double ownFill    = ownArea > 0.0 ? area / ownArea : 0.0;
		// corners cut off on the slant (unscanned corners closed with a straight line) take a good
		// part of the rectangle: an outline with a fifth of its length on the diagonal needs to fill
		// only 0.1 less of it. An L-shaped house has no diagonals and keeps its shape
		double fill = minFill;
		{
			const double angle = ( c4 != 0.0 || s4 != 0.0 ) ? std::atan2( s4, c4 ) / 4.0 : mainDirection( b.outer );
			double diagonal = 0.0, total = 0.0;
			for ( size_t k = 0; k < b.outer.size(); ++k )
			{
				const Point& p = b.outer[k];
				const Point& q = b.outer[( k + 1 ) % b.outer.size()];
				const double len = std::hypot( q.x - p.x, q.y - p.y );
				double rel = std::fmod( std::fabs( std::atan2( q.y - p.y, q.x - p.x ) - angle ), PI / 2.0 );
				total += len;
				if ( rel > PI / 9.0 && rel < PI / 2.0 - PI / 9.0 ) diagonal += len;
			}
			if ( total > 0.0 && diagonal >= 0.2 * total ) fill = minFill - 0.1;
		}
		// the street's direction unless the building's own rectangle fits it clearly better
		const bool useStreet = streetFill >= fill && streetFill >= ownFill - 0.05;
		if ( !useStreet && ownFill < fill ) continue;
		Ring rect = useStreet ? street : own;
		if ( SignedArea( rect ) < 0.0 ) std::reverse( rect.begin(), rect.end() );
		// ... when the rectangle runs along its walls: a jagged house's long sides lie along it, a star's do not (half of
		// them at 45 degrees: the sparse test scan's 12 m star, 72 % of its rectangle, became that rectangle, 34 % larger)
		if ( lostWalls( b.outer, rect, metre, 1.0 * metre ) > 0.34 ) continue;
		b.outer = rect;
		b.holes.clear();
		b.area = std::fabs( SignedArea( rect ) );
		double perimeter = 0.0;
		for ( size_t k = 0; k < rect.size(); ++k ) perimeter += std::hypot( rect[( k + 1 ) % 4].x - rect[k].x, rect[( k + 1 ) % 4].y - rect[k].y );
		b.perimeter = perimeter;
		++redrawn;
	}
	return redrawn;
}

Ring Silhouette( const std::vector<unsigned char>& occupancyIn, int cols, int rows,
                 double cellSize, double unit, double closeMetres, bool standOnGround, bool fullWidth )
{
	Ring result;
	if ( cols < 3 || rows < 3 || occupancyIn.size() != static_cast<size_t>( cols ) * rows || cellSize <= 0.0 )
	{
		return result;
	}
	const double metre = ( unit > 0.0 ) ? unit : 1.0;
	std::vector<unsigned char> occupancy = occupancyIn;
	if ( standOnGround )
	{
		// lone specks (nothing around them) would stand up as spikes: drop them
		std::vector<unsigned char> kept( occupancy.size(), 0 );
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t c = static_cast<size_t>( y ) * cols + x;
				if ( !occupancy[c] ) continue;
				int around = 0;
				for ( int dy = -1; dy <= 1; ++dy )
				{
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int xx = x + dx, yy = y + dy;
						if ( ( dx || dy ) && xx >= 0 && yy >= 0 && xx < cols && yy < rows && occupancy[static_cast<size_t>( yy ) * cols + xx] ) ++around;
					}
				}
				if ( around >= 2 ) kept[c] = 1;
			}
		}
		// the skyline: the highest thing in each column
		std::vector<int> top( static_cast<size_t>( cols ), -1 );
		for ( int x = 0; x < cols; ++x )
		{
			for ( int y = rows - 1; y >= 0; --y ) if ( kept[static_cast<size_t>( y ) * cols + x] ) { top[static_cast<size_t>( x )] = y; break; }
		}
		int first = -1, last = -1;
		for ( int x = 0; x < cols; ++x ) if ( top[static_cast<size_t>( x )] >= 0 ) { if ( first < 0 ) first = x; last = x; }
		if ( first < 0 ) return result;
		if ( fullWidth )
		{
			// from the first column to the last: the ends take the nearest height seen
			for ( int x = 0; x < first; ++x ) top[static_cast<size_t>( x )] = top[static_cast<size_t>( first )];
			for ( int x = last + 1; x < cols; ++x ) top[static_cast<size_t>( x )] = top[static_cast<size_t>( last )];
			first = 0;
			last  = cols - 1;
		}
		if ( last - first < 2 ) return result;
		// columns with nothing in them (a gap in the scan) take the line between their neighbours
		for ( int x = first; x <= last; )
		{
			if ( top[static_cast<size_t>( x )] >= 0 ) { ++x; continue; }
			int y = x; while ( top[static_cast<size_t>( y )] < 0 ) ++y;
			const int a = top[static_cast<size_t>( x - 1 )], b = top[static_cast<size_t>( y )];
			for ( int k = x; k < y; ++k ) top[static_cast<size_t>( k )] = a + ( b - a ) * ( k - x + 1 ) / ( y - x + 1 );
			x = y;
		}
		// dips in the skyline narrower than 'closeMetres' x 3 (3 m by default) are gaps in the scan - a tree or a
		// lamp post in front of the facade, the top of the wall caught only here and there from the street - not
		// the shape of the building, and are closed up to the lower of their two sides (a 1D closing: the
		// running maximum, then the running minimum). A real lower wing or a gap between two towers is wider.
		// (On a street scan the side views went up and down by several metres every half metre.)
		{
			const int w = std::max( 1, static_cast<int>( std::lround( 1.5 * closeMetres * metre / cellSize ) ) );
			std::vector<int> wide( top.begin() + first, top.begin() + last + 1 ), closed( wide.size() );
			const int n = static_cast<int>( wide.size() );
			for ( int i = 0; i < n; ++i )
			{
				int m = -1;
				for ( int k = std::max( 0, i - w ); k <= std::min( n - 1, i + w ); ++k ) m = std::max( m, top[static_cast<size_t>( first + k )] );
				wide[static_cast<size_t>( i )] = m;
			}
			for ( int i = 0; i < n; ++i )
			{
				int m = std::numeric_limits<int>::max();
				for ( int k = std::max( 0, i - w ); k <= std::min( n - 1, i + w ); ++k ) m = std::min( m, wide[static_cast<size_t>( k )] );
				closed[static_cast<size_t>( i )] = m;
			}
			for ( int i = 0; i < n; ++i ) top[static_cast<size_t>( first + i )] = std::max( top[static_cast<size_t>( first + i )], closed[static_cast<size_t>( i )] );
		}
		// the roof line as a stepped profile, then simplified (Douglas-Peucker) so gentle changes are
		// straight lines while real steps (a lower wing, a tower, a spire) stay
		std::vector<Point> profile;
		for ( int x = first; x <= last; ++x )
		{
			const double h = ( top[static_cast<size_t>( x )] + 1 ) * cellSize;
			profile.push_back( { x * cellSize, h } );
			profile.push_back( { ( x + 1 ) * cellSize, h } );
		}
		const double tolerance = std::max( cellSize, 0.3 * metre );
		std::vector<char> keep( profile.size(), 0 );
		keep.front() = keep.back() = 1;
		std::vector<std::pair<size_t, size_t>> spans( 1, { 0, profile.size() - 1 } );
		while ( !spans.empty() )
		{
			const auto span = spans.back(); spans.pop_back();
			const Point& a = profile[span.first];
			const Point& b = profile[span.second];
			const double dx = b.x - a.x, dy = b.y - a.y, len = std::hypot( dx, dy );
			double worst = -1.0; size_t at = span.first;
			for ( size_t i = span.first + 1; i < span.second; ++i )
			{
				const double dist = ( len > 0.0 ) ? std::fabs( dy * ( profile[i].x - a.x ) - dx * ( profile[i].y - a.y ) ) / len
				                                  : std::hypot( profile[i].x - a.x, profile[i].y - a.y );
				if ( dist > worst ) { worst = dist; at = i; }
			}
			if ( worst > tolerance ) { keep[at] = 1; spans.push_back( { span.first, at } ); spans.push_back( { at, span.second } ); }
		}
		// counter-clockwise: along the ground, up the far end, back along the roof line, down
		result.push_back( { profile.front().x, 0.0 } );
		result.push_back( { profile.back().x, 0.0 } );
		for ( size_t i = profile.size(); i-- > 0; ) if ( keep[i] ) result.push_back( profile[i] );
		return result;
	}
	Params p;
	p.cellSize       = cellSize;
	p.closeCells     = std::max( 1, static_cast<int>( std::ceil( closeMetres * metre / ( 2.0 * cellSize ) - 1e-9 ) ) );
	p.openCells      = 0;
	p.minArea        = 4.0 * cellSize * cellSize;      // specks
	p.holeArea       = 1e15;                           // a facade is solid: fill every hole
	p.splitByHeight  = false;
	p.square         = false;
	p.edges          = 1;                              // straight lines
	p.squareShare    = 0.0;
	p.smoothing      = 1;
	p.rightAngles    = false;
	p.unit           = metre;
	p.unseenFillArea = 0.0;
	std::vector<int> labels;
	Stats stats;
	std::vector<Building> shapes = Extract( occupancy, std::vector<float>(), cols, rows, 0.0, 0.0, p, labels, stats );
	const Building* largest = nullptr;
	for ( const Building& b : shapes )
	{
		if ( b.outer.size() >= 3 && ( !largest || b.area > largest->area ) )
		{
			largest = &b;
		}
	}
	if ( largest )
	{
		result = largest->outer;
	}
	return result;
}

std::vector<Ring> WallFaces( const Ring& wallsIn, const std::vector<FacePoint>& points,
                             double cellSize, double unit, double minWall, double depth, double front, double closeMetres )
{
	std::vector<Ring> faces;
	Ring walls = wallsIn;
	if ( walls.size() < 3 || cellSize <= 0.0 ) return faces;
	if ( SignedArea( walls ) < 0.0 ) std::reverse( walls.begin(), walls.end() );
	const double metre = ( unit > 0.0 ) ? unit : 1.0;
	double height = 0.0;
	for ( const FacePoint& p : points ) height = std::max( height, p.h );
	const int rows = static_cast<int>( height / cellSize ) + 2;
	faces.resize( walls.size() );
	for ( size_t e = 0; e < walls.size(); ++e )
	{
		const Point& A = walls[e];
		const Point& B = walls[( e + 1 ) % walls.size()];
		const double L = std::hypot( B.x - A.x, B.y - A.y );
		if ( L < minWall * metre || rows < 3 ) continue;
		const double ex = ( B.x - A.x ) / L, ey = ( B.y - A.y ) / L;
		const double nx = ey, ny = -ex; // outward: the ring is counter-clockwise
		const int cols = std::max( 3, static_cast<int>( std::ceil( L / cellSize - 1e-9 ) ) );
		if ( static_cast<long long>( cols ) * rows > 20000000LL ) continue;
		std::vector<unsigned char> occ( static_cast<size_t>( cols ) * rows, 0 );
		std::vector<double> highest( static_cast<size_t>( cols ), -1.0 ); // the highest point of each column
		for ( const FacePoint& p : points )
		{
			const double px = p.x - A.x, py = p.y - A.y;
			const double u = px * ex + py * ey, d = px * nx + py * ny;
			if ( u < 0.0 || u >= L || d > front * metre || d < -depth * metre || p.h < 0.0 ) continue;
			const int cu = std::min( cols - 1, static_cast<int>( u / cellSize ) ), cv = static_cast<int>( p.h / cellSize );
			if ( cv >= rows ) continue;
			occ[static_cast<size_t>( cv ) * cols + cu] = 1;
			highest[static_cast<size_t>( cu )] = std::max( highest[static_cast<size_t>( cu )], p.h );
		}
		Ring face = Silhouette( occ, cols, rows, cellSize, unit, closeMetres, true, true );
		for ( Point& q : face ) q.x = std::min( q.x, L ); // the last column ends at the corner
		// the skyline stands on the tops of the cells, up to a cell over the highest points (a flat roof 8.4 m up drawn at
		// 8.7 m on 0.3 m cells: the shared test scan's flat roofs 0.17 to 0.30 m too high, R09): down by how far the cells'
		// tops stand over the points in them, the middle of the columns'
		{
			std::vector<double> over;
			for ( int cu = 0; cu < cols; ++cu )
			{
				const double h = highest[static_cast<size_t>( cu )];
				if ( h < 0.0 ) continue;
				over.push_back( ( std::floor( h / cellSize ) + 1.0 ) * cellSize - h );
			}
			if ( !over.empty() && face.size() >= 3 )
			{
				std::nth_element( over.begin(), over.begin() + static_cast<long>( over.size() / 2 ), over.end() );
				const double down = over[over.size() / 2];
				for ( Point& q : face ) if ( q.y > 0.0 ) q.y = std::max( 0.0, q.y - down );
			}
		}
		faces[e] = face;
	}
	return faces;
}

//! a strip narrower than this (m) and 2.5 times as tall, found only by being set back, is no window
static const double kSlotWidth = 1.1;
//! a closed shutter or a door flush with the wall is darker than this share of the wall's light tone
static const float kShutterDark = 0.6f;

bool PiecesApart( const std::vector<unsigned char>& wall, const std::vector<float>& depth, const std::vector<float>& bright,
                  int cols, int rows, double cellSize, double unit,
                  double ax0, double ax1, double ay0, double ay1, double bx0, double bx1, double by0, double by1,
                  bool stacked, char* why, size_t whySize )
{
	const size_t n = static_cast<size_t>( cols ) * rows;
	if ( why && whySize ) why[0] = '\0';
	if ( cols <= 0 || rows <= 0 || wall.size() != n || cellSize <= 0.0 ) return false;
	const double metre = ( unit > 0.0 ) ? unit : 1.0;
	const double step = 0.2 * metre;
	auto colOf = [&]( double u ) { return std::min( cols - 1, std::max( 0, static_cast<int>( std::floor( u / cellSize + 1e-6 ) ) ) ); };
	auto rowOf = [&]( double v ) { return std::min( rows - 1, std::max( 0, static_cast<int>( std::floor( v / cellSize + 1e-6 ) ) ) ); };
	// (the cells a span covers: from the cell its start falls in to the cell just before its end - a box's edges lie on cell edges)
	auto lastOf = [&]( double s ) { return static_cast<int>( std::ceil( s / cellSize - 1e-6 ) ) - 1; };
	if ( !stacked )
	{
		if ( bx0 < ax0 ) { std::swap( ax0, bx0 ); std::swap( ax1, bx1 ); std::swap( ay0, by0 ); std::swap( ay1, by1 ); }
		const int c0 = std::max( 0, static_cast<int>( std::floor( ax1 / cellSize + 1e-6 ) ) ), c1 = std::min( cols - 1, lastOf( bx0 ) );
		const double y0 = std::max( ay0, by0 ), y1 = std::min( ay1, by1 );
		if ( c1 < c0 || y1 - y0 < cellSize ) return false;
		// 1. the any-point test: per 0.2 m step of the shared height, wall when one of the gap's cells there has a point near the face
		const int steps = std::max( 1, static_cast<int>( std::lround( ( y1 - y0 ) / step ) ) );
		const double h = ( y1 - y0 ) / steps;
		int walled = 0;
		for ( int s = 0; s < steps; ++s )
		{
			const int r0 = rowOf( y0 + s * h ), r1 = std::max( r0, std::min( rows - 1, lastOf( y0 + ( s + 1 ) * h ) ) );
			bool w = false;
			for ( int r = r0; r <= r1 && !w; ++r )
				for ( int c = c0; c <= c1 && !w; ++c ) w = wall[static_cast<size_t>( r ) * cols + c] != 0;
			walled += w ? 1 : 0;
		}
		const bool anyPoint = steps >= 2 && walled * 5 >= steps * 4;
		// 2. the gap against the wall round the pair and against the pair's insides, in depth and in brightness (medians). The gap at the
		// grid's cells: per row, its cell nearest the wall round (a 0.22 m pier fills one 0.125 m cell in some rows, its neighbour's
		// in others - the any-point test's "a point there" read per row)
		std::vector<float> gD, gB, wD, wB, iD, iB;
		const bool haveDepth = depth.size() == n, haveBright = bright.size() == n;
		auto take = [&]( int c, int r, std::vector<float>& D, std::vector<float>& B, bool inside )
		{
			const size_t i = static_cast<size_t>( r ) * cols + c;
			if ( haveDepth )
			{
				if ( !isNaN( depth[i] ) ) D.push_back( depth[i] );
				else if ( inside ) D.push_back( static_cast<float>( -2.5 * metre ) ); // (no points inside an opening: seen through)
			}
			if ( haveBright && !isNaN( bright[i] ) ) B.push_back( bright[i] );
		};
		for ( int box = 0; box < 2; ++box )
		{
			const double x0 = box ? bx0 : ax0, x1 = box ? bx1 : ax1, yb0 = box ? by0 : ay0, yb1 = box ? by1 : ay1;
			for ( int r = rowOf( yb0 ); r <= std::min( rows - 1, lastOf( yb1 ) ); ++r )
				for ( int c = colOf( x0 ); c <= std::min( cols - 1, lastOf( x1 ) ); ++c ) take( c, r, iD, iB, true );
		}
		const double head = std::max( ay1, by1 ), sill = std::min( ay0, by0 );
		for ( int band = 0; band < 2; ++band )
		{
			const double v0 = band ? head + 0.1 * metre : sill - 0.6 * metre, v1 = band ? head + 0.6 * metre : sill - 0.1 * metre;
			if ( v1 <= 0.0 || v0 >= rows * cellSize ) continue;
			for ( int r = rowOf( std::max( 0.0, v0 ) ); r <= std::min( rows - 1, lastOf( v1 ) ); ++r )
				for ( int c = colOf( ax0 ); c <= std::min( cols - 1, lastOf( bx1 ) ); ++c ) take( c, r, wD, wB, false );
		}
		auto median = []( std::vector<float> v ) { std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( v.size() / 2 ), v.end() ); return static_cast<double>( v[v.size() / 2] ); };
		const double mw = wD.size() >= 3 ? median( wD ) : 0.0, bw = wB.size() >= 3 ? median( wB ) : 0.0;
		for ( int r = rowOf( y0 ); r <= std::min( rows - 1, lastOf( y1 ) ); ++r )
		{
			float pd = std::numeric_limits<float>::quiet_NaN(), pb = pd;
			for ( int c = c0; c <= c1; ++c )
			{
				const size_t i = static_cast<size_t>( r ) * cols + c;
				if ( haveDepth && !isNaN( depth[i] ) && ( isNaN( pd ) || std::fabs( depth[i] - mw ) < std::fabs( pd - mw ) ) ) pd = depth[i];
				if ( haveBright && !isNaN( bright[i] ) && ( isNaN( pb ) || std::fabs( bright[i] - bw ) < std::fabs( pb - bw ) ) ) pb = bright[i];
			}
			if ( !isNaN( pd ) ) gD.push_back( pd );
			if ( !isNaN( pb ) ) gB.push_back( pb );
		}
		bool likeDepth = false, likeBright = false;
		double mg = 0.0, mi = 0.0, bg = 0.0, bi = 0.0;
		if ( !gD.empty() && wD.size() >= 3 && iD.size() >= 3 )
		{
			mg = median( gD ); mi = median( iD );
			likeDepth = std::fabs( mg - mw ) < std::fabs( mg - mi );
		}
		if ( !gB.empty() && wB.size() >= 3 && iB.size() >= 3 )
		{
			bg = median( gB ); bi = median( iB );
			likeBright = std::fabs( bg - bw ) < std::fabs( bg - bi );
		}
		const bool apart = anyPoint && ( likeDepth || likeBright );
		if ( why && whySize )
			std::snprintf( why, whySize, "beside, gap %.2f m, wall at %d of %d steps; depth gap %.2f wall %.2f inside %.2f m%s; light gap %.0f wall %.0f inside %.0f%s -> %s",
			               ( bx0 - ax1 ) / metre, walled, steps, mg / metre, mw / metre, mi / metre, likeDepth ? " (like the wall)" : "", bg, bw, bi,
			               likeBright ? " (like the wall)" : "", apart ? "apart" : "joined" );
		return apart;
	}
	// one over the other: the any-point test across their shared width
	if ( by0 < ay0 ) { std::swap( ax0, bx0 ); std::swap( ax1, bx1 ); std::swap( ay0, by0 ); std::swap( ay1, by1 ); }
	const int r0 = std::max( 0, static_cast<int>( std::floor( ay1 / cellSize + 1e-6 ) ) ), r1 = std::min( rows - 1, lastOf( by0 ) );
	const double x0 = std::max( ax0, bx0 ), x1 = std::min( ax1, bx1 );
	if ( r1 < r0 || x1 - x0 < cellSize ) return false;
	const int steps = std::max( 1, static_cast<int>( std::lround( ( x1 - x0 ) / step ) ) );
	const double w = ( x1 - x0 ) / steps;
	int walled = 0;
	for ( int s = 0; s < steps; ++s )
	{
		const int c0 = colOf( x0 + s * w ), c1 = std::max( c0, std::min( cols - 1, lastOf( x0 + ( s + 1 ) * w ) ) );
		bool on = false;
		for ( int r = r0; r <= r1 && !on; ++r )
			for ( int c = c0; c <= c1 && !on; ++c ) on = wall[static_cast<size_t>( r ) * cols + c] != 0;
		walled += on ? 1 : 0;
	}
	const bool apart = steps >= 2 && walled * 5 >= steps * 4;
	if ( why && whySize )
		std::snprintf( why, whySize, "stacked, gap %.2f m, wall at %d of %d steps -> %s", ( by0 - ay1 ) / metre, walled, steps, apart ? "apart" : "joined" );
	return apart;
}

std::vector<Opening> Openings( const std::vector<unsigned char>& wall, const std::vector<float>& depthIn,
                               const std::vector<float>& brightIn, const std::vector<unsigned char>& front,
                               int cols, int rows, double cellSize, double unit,
                               double minSize, double maxWidth, double maxHeight , double tallDoorSill, bool speckleFilled, double slenderMaxHeight, bool pierGuard, std::vector<unsigned char>* pierCells,
                               bool joinTestC )
{
	// (joinTestC: the joining test (c) - PiecesApart - takes the light-wall pier guard's place at its three joins)
	const char* joinDebug = joinTestC ? std::getenv( "LCM_JOINC_DEBUG" ) : nullptr;
	// (the developer's measure of the trial, LCM_JOINC_STAGES: which of its joins take the test - 1 the fill's piers, 2 the column
	// splits, 4 the panes; all three when not set)
	const int stagesC = !joinTestC ? 0 : std::getenv( "LCM_JOINC_STAGES" ) ? std::atoi( std::getenv( "LCM_JOINC_STAGES" ) ) : 7;
	if ( joinTestC ) pierGuard = false;
	std::vector<Opening> result;
	const size_t n = static_cast<size_t>( cols ) * rows;
	if ( cols < 5 || rows < 5 || wall.size() != n || cellSize <= 0.0 )
	{
		return result;
	}
	const double metre = ( unit > 0.0 ) ? unit : 1.0;
	auto cellsOf = [&]( double metres ) { return std::max( 1, static_cast<int>( std::ceil( metres * metre / cellSize - 1e-9 ) ) ); };
	const bool haveDepth  = ( depthIn.size() == n );
	const bool haveBright = ( brightIn.size() == n );
	// a scan with no colours and no intensity has no brightness grid (nor, seen from nowhere, a depth grid): every cell then
	// unknown (NaN), so each read below stays in bounds - several read it without asking (30 Nov 2026: the 3D outline with
	// windows of Aniq's St Peter GLB - a 3D model's corners, its colour a picture - crashed Leica reading the empty grid)
	const std::vector<float> unknown( haveDepth && haveBright ? 0 : n, std::numeric_limits<float>::quiet_NaN() );
	const std::vector<float>& depth  = haveDepth ? depthIn : unknown;
	const std::vector<float>& bright = haveBright ? brightIn : unknown;

	// ---- what was seen of the wall: its surface, or something behind it (the back of an arcade,
	// the room behind a window) ----
	const float recess = static_cast<float>( -0.10 * metre );
	std::vector<unsigned char> seen( n, 0 );
	for ( size_t i = 0; i < n; ++i ) seen[i] = wall[i] || ( haveDepth && !isNaN( depth[i] ) && depth[i] < recess );
	// the ground line along the wall: the lowest thing seen, taken over 1.5 m either side so the
	// piers of an arcade carry it across the arches between them
	std::vector<int> groundRow( static_cast<size_t>( cols ), rows );
	{
		std::vector<int> lowestSeen( static_cast<size_t>( cols ), rows );
		for ( int x = 0; x < cols; ++x )
		{
			for ( int y = 0; y < rows; ++y ) if ( seen[static_cast<size_t>( y ) * cols + x] ) { lowestSeen[static_cast<size_t>( x )] = y; break; }
		}
		const int reach = cellsOf( 1.5 );
		for ( int x = 0; x < cols; ++x )
		{
			int g = rows;
			for ( int xx = std::max( 0, x - reach ); xx <= std::min( cols - 1, x + reach ); ++xx ) g = std::min( g, lowestSeen[static_cast<size_t>( xx )] );
			groundRow[static_cast<size_t>( x )] = g;
		}
		{
			// shopfronts wider than 3 m between piers: the ground line runs straight from pier foot
			// to pier foot. A column stands on the ground when its lowest point is within half a
			// metre of the wall's usual foot (the lowest tenth of columns)
			std::vector<int> have;
			for ( int v : lowestSeen ) if ( v < rows ) have.push_back( v );
			if ( !have.empty() )
			{
				const size_t k = have.size() / 10;
				std::nth_element( have.begin(), have.begin() + static_cast<long>( k ), have.end() );
				const int foot = have[k] + cellsOf( 0.5 );
				std::vector<int> leftFoot( static_cast<size_t>( cols ), -1 ), rightFoot( static_cast<size_t>( cols ), -1 );
				for ( int x = 0, last = -1; x < cols; ++x ) { if ( lowestSeen[static_cast<size_t>( x )] <= foot ) last = x; leftFoot[static_cast<size_t>( x )] = last; }
				for ( int x = cols - 1, last = -1; x >= 0; --x ) { if ( lowestSeen[static_cast<size_t>( x )] <= foot ) last = x; rightFoot[static_cast<size_t>( x )] = last; }
				for ( int x = 0; x < cols; ++x )
				{
					const int a = leftFoot[static_cast<size_t>( x )], b = rightFoot[static_cast<size_t>( x )];
					int line = rows;
					if ( a >= 0 && b >= 0 && b > a )
						line = static_cast<int>( std::lround( lowestSeen[static_cast<size_t>( a )] + ( lowestSeen[static_cast<size_t>( b )] - lowestSeen[static_cast<size_t>( a )] ) * static_cast<double>( x - a ) / ( b - a ) ) );
					else if ( a >= 0 ) line = lowestSeen[static_cast<size_t>( a )];
					else if ( b >= 0 ) line = lowestSeen[static_cast<size_t>( b )];
					groundRow[static_cast<size_t>( x )] = std::min( groundRow[static_cast<size_t>( x )], line );
				}
			}
		}
	}

	// ---- the wall's extent: what was seen, closed over a metre, holes filled ----
	std::vector<unsigned char> extent = seen;
	const int closeBig = std::max( 1, static_cast<int>( std::ceil( 1.0 * metre / ( 2.0 * cellSize ) - 1e-9 ) ) );
	for ( int i = 0; i < closeBig; ++i ) dilate( extent, cols, rows );
	for ( int i = 0; i < closeBig; ++i ) erode( extent, cols, rows );
	{
		// everything not reachable from the grid's top or sides through empty cells is inside the
		// wall; below the ground line is outside, but nothing is reached through it - so an arch
		// or a doorway open to the ground still counts as inside
		std::vector<unsigned char> outside( n, 0 );
		for ( int x = 0; x < cols; ++x )
		{
			for ( int y = 0; y < groundRow[static_cast<size_t>( x )] && y < rows; ++y )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( !extent[i] ) outside[i] = 1;
			}
		}
		std::vector<size_t> stack;
		auto push = [&]( size_t i ) { if ( !extent[i] && !outside[i] ) { outside[i] = 1; stack.push_back( i ); } };
		for ( int x = 0; x < cols; ++x ) push( static_cast<size_t>( rows - 1 ) * cols + x );
		for ( int y = 0; y < rows; ++y ) { push( static_cast<size_t>( y ) * cols ); push( static_cast<size_t>( y ) * cols + cols - 1 ); }
		while ( !stack.empty() )
		{
			const size_t i = stack.back(); stack.pop_back();
			const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
			if ( x > 0 ) push( i - 1 );
			if ( x + 1 < cols ) push( i + 1 );
			if ( y > 0 ) push( i - cols );
			if ( y + 1 < rows ) push( i + cols );
		}
		for ( size_t i = 0; i < n; ++i ) if ( !outside[i] ) extent[i] = 1;
	}
	// only the wall's inside, away from its edge, can hold an opening
	std::vector<unsigned char> inside = extent;
	for ( int i = 0; i < 2; ++i ) erode( inside, cols, rows );

	// ---- how light the wall is around each cell (within 3 m sideways, 1.5 m up and down): a
	// window is much darker than the wall around it, whether that part of the wall is in the sun
	// or in shade ----
	std::vector<float> localBright;
	if ( haveBright )
	{
		std::vector<double> sum( ( static_cast<size_t>( cols ) + 1 ) * ( rows + 1 ), 0.0 );
		std::vector<int>    cnt( sum.size(), 0 );
		const size_t stride = static_cast<size_t>( cols ) + 1;
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				const bool ok = extent[i] && !isNaN( bright[i] );
				const size_t t = static_cast<size_t>( y + 1 ) * stride + ( x + 1 );
				sum[t] = sum[t - 1] + sum[t - stride] - sum[t - stride - 1] + ( ok ? bright[i] : 0.0 );
				cnt[t] = cnt[t - 1] + cnt[t - stride] - cnt[t - stride - 1] + ( ok ? 1 : 0 );
			}
		}
		const int rx = cellsOf( 3.0 ), ry = cellsOf( 1.5 );
		localBright.assign( n, std::numeric_limits<float>::quiet_NaN() );
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const int x0 = std::max( 0, x - rx ), x1 = std::min( cols, x + rx + 1 );
				const int y0 = std::max( 0, y - ry ), y1 = std::min( rows, y + ry + 1 );
				auto at = [&]( int xx, int yy ) { return static_cast<size_t>( yy ) * stride + xx; };
				const int    c = cnt[at( x1, y1 )] - cnt[at( x0, y1 )] - cnt[at( x1, y0 )] + cnt[at( x0, y0 )];
				const double v = sum[at( x1, y1 )] - sum[at( x0, y1 )] - sum[at( x1, y0 )] + sum[at( x0, y0 )];
				if ( c >= 30 ) localBright[static_cast<size_t>( y ) * cols + x] = static_cast<float>( v / c );
			}
		}
	}
	// the top of the wall along its length: a shadow under the eave is not a window
	std::vector<int> topRow( static_cast<size_t>( cols ), -1 );
	for ( int x = 0; x < cols; ++x )
	{
		for ( int y = rows - 1; y >= 0; --y )
		{
			if ( extent[static_cast<size_t>( y ) * cols + x] ) { topRow[static_cast<size_t>( x )] = y; break; }
		}
	}

	// ---- the wall's points with the scanning speckle closed (gaps up to two cells) ----
	std::vector<unsigned char> solid = wall;
	dilate( solid, cols, rows );
	erode( solid, cols, rows );
	// ... but not a slot: a gap two cells wide that runs 0.6 m or more up and down is a narrow pane (an open louvre
	// window 30 cm wide, seen through to nothing), not speckle - the closing had filled those in
	{
		std::vector<int> down( n, 0 ), up( n, 0 ), left( n, 0 ), right( n, 0 );
		for ( int x = 0; x < cols; ++x )
		{
			for ( int y = 0; y < rows; ++y ) { const size_t i = static_cast<size_t>( y ) * cols + x; down[i] = wall[i] ? 0 : ( y > 0 ? down[i - cols] : 0 ) + 1; }
			for ( int y = rows - 1; y >= 0; --y ) { const size_t i = static_cast<size_t>( y ) * cols + x; up[i] = wall[i] ? 0 : ( y + 1 < rows ? up[i + cols] : 0 ) + 1; }
		}
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x ) { const size_t i = static_cast<size_t>( y ) * cols + x; left[i] = wall[i] ? 0 : ( x > 0 ? left[i - 1] : 0 ) + 1; }
			for ( int x = cols - 1; x >= 0; --x ) { const size_t i = static_cast<size_t>( y ) * cols + x; right[i] = wall[i] ? 0 : ( x + 1 < cols ? right[i + 1] : 0 ) + 1; }
		}
		const int tall = cellsOf( 0.6 );
		for ( size_t i = 0; i < n; ++i )
		{
			if ( wall[i] || !solid[i] ) continue;
			if ( up[i] + down[i] - 1 >= tall && left[i] + right[i] - 1 >= 2 ) solid[i] = 0;
		}
	}

	// ---- opening evidence per cell: dark, recessed, or empty ----
	// something standing in front of the wall (a tree, a car) hides it: those cells, and empty
	// cells within half a metre of them, are no evidence of an opening either way
	std::vector<unsigned char> nearFront = front.empty() ? std::vector<unsigned char>( n, 0 ) : front;
	for ( int i = 0; i < cellsOf( 0.5 ); ++i ) dilate( nearFront, cols, rows );
	std::vector<unsigned char> dark( n, 0 ), recessed( n, 0 ), candidate( n, 0 );
	for ( size_t i = 0; i < n; ++i )
	{
		if ( !inside[i] ) continue;
		if ( !front.empty() && front[i] && !wall[i] ) continue;
		if ( haveBright && !isNaN( bright[i] ) && !isNaN( localBright[i] ) && bright[i] < 0.66f * localBright[i] ) dark[i] = 1;
		if ( haveDepth && !isNaN( depth[i] ) && depth[i] < recess ) recessed[i] = 1;
		const bool empty = !solid[i] && !recessed[i] && !dark[i];
		candidate[i] = dark[i] || recessed[i] || ( empty && !nearFront[i] );
	}
	// (speckleFilled: a cell inside the wall with 5 or more of its 8 neighbours dark or set back is opening too - the bars of a gate across a
	// doorway, a tracery's thin stone across a window: one patch for the whole opening, not fragments a cell apart; one pass, so a
	// wall 2 cells thick between two windows stays). Not within a metre of the grid's ends: there the next wall's return reads as set
	// back, and an opening beside it stays apart from it
	// (pierGuard: a light wall cell - wall, not dark - in an upright run of them 0.6 m or more is a pier between two openings: a
	// thin mullion or a glazing bar shares its cells with the glass round it and reads dark)
	std::vector<unsigned char> lightWall;
	if ( pierGuard || pierCells )
	{
		lightWall.assign( n, 0 );
		for ( size_t i = 0; i < n; ++i ) lightWall[i] = wall[i] && !dark[i] && !recessed[i];
	}
	std::vector<unsigned char> pierCell;
	if ( pierGuard )
	{
		pierCell.assign( n, 0 );
		const int run = cellsOf( 0.6 );
		for ( int x = 0; x < cols; ++x )
			for ( int y = 0; y < rows; )
			{
				auto light = [&]( int yy ) { return lightWall[static_cast<size_t>( yy ) * cols + x] != 0; };
				if ( !light( y ) ) { ++y; continue; }
				int y1 = y;
				while ( y1 + 1 < rows && light( y1 + 1 ) ) ++y1;
				if ( y1 - y + 1 >= run ) for ( int yy = y; yy <= y1; ++yy ) pierCell[static_cast<size_t>( yy ) * cols + x] = 1;
				y = y1 + 1;
			}
	}
	// (joinTestC: a strip one or two cells wide of cells with points on the face, an opening's cells either side of it, is a pier the fill
	// leaves alone when the joining test (c) keeps the two sides apart over the rows it runs: the cells 0.3 m either side its insides,
	// the wall 0.1 to 0.6 m over and under it the wall round them; at 0.125 m cells a 0.22 m pier takes one cell in some rows, two in
	// others)
	std::vector<unsigned char> pierC;
	if ( speckleFilled && ( stagesC & 1 ) )
	{
		pierC.assign( n, 0 );
		const int endCells = cellsOf( 1.0 ), side = cellsOf( 0.3 );
		auto open = [&]( int x, int y ) { const size_t i = static_cast<size_t>( y ) * cols + x; return candidate[i] && ( dark[i] || recessed[i] ); };
		auto stone = [&]( int x, int y ) { const size_t i = static_cast<size_t>( y ) * cols + x; return !candidate[i] && inside[i] && wall[i] && ( front.empty() || !front[i] ); };
		for ( int w = 1; w <= 2; ++w )
			for ( int x = std::max( 1 + side, endCells ); x + w + side < cols && x + w - 1 < cols - endCells; ++x )
			{
				// (a row of the strip: an opening's cell just left and just right of it, and in it a cell with points that is no opening's)
				auto strip = [&]( int y )
				{
					if ( !open( x - 1, y ) || !open( x + w, y ) ) return false;
					bool any = false;
					for ( int c = x; c < x + w; ++c ) any = any || stone( c, y );
					return any;
				};
				for ( int y = 1; y + 1 < rows; )
				{
					if ( !strip( y ) ) { ++y; continue; }
					int y1 = y;
					while ( y1 + 2 < rows && strip( y1 + 1 ) ) ++y1;
					char why[256] = "";
					const bool apart = y1 >= y + 2 && PiecesApart( wall, depth, bright, cols, rows, cellSize, unit, ( x - side ) * cellSize, x * cellSize, y * cellSize, ( y1 + 1.0 ) * cellSize,
					                                               ( x + w ) * cellSize, ( x + w + side ) * cellSize, y * cellSize, ( y1 + 1.0 ) * cellSize, false, why, sizeof( why ) );
					if ( joinDebug && y1 >= y + 2 ) std::fprintf( stderr, "JOINC fill strip %d-%d rows %d-%d: %s\n", x, x + w - 1, y, y1, why );
					if ( apart )
						for ( int yy = y; yy <= y1; ++yy )
							for ( int c = x; c < x + w; ++c ) pierC[static_cast<size_t>( yy ) * cols + c] = 1;
					y = y1 + 1;
				}
			}
	}
	if ( speckleFilled )
	{
		std::vector<unsigned char> filled = candidate;
		const int endCells = cellsOf( 1.0 );
		for ( int y = 1; y + 1 < rows; ++y )
			for ( int x = std::max( 1, endCells ); x + 1 < cols && x < cols - endCells; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( candidate[i] || !inside[i] || ( !front.empty() && front[i] && !wall[i] ) || ( pierGuard && pierCell[i] ) || ( !pierC.empty() && pierC[i] ) ) continue;
				// (dark or set back round it - glass, a doorway's shadow - not merely unseen)
				int around = 0;
				for ( const size_t j : { i - 1, i + 1, i - cols, i + cols, i - cols - 1, i - cols + 1, i + cols - 1, i + cols + 1 } )
					around += ( candidate[j] && ( dark[j] || recessed[j] ) ) ? 1 : 0;
				if ( around >= 5 ) filled[i] = 1;
			}
		candidate.swap( filled );
	}
	if ( pierCells ) *pierCells = lightWall;

#ifdef RT_FULL
	// the harness: every wall's grids as a picture (RT_WALLDBG=<dir>): wall grey, dark blue, recessed green,
	// empty candidate red, something in front magenta, the ground line yellow, the extent's edge white
	std::vector<unsigned char> dbgImage;
	const char* dbgDir = std::getenv( "RT_WALLDBG" );
	if ( dbgDir && *dbgDir )
	{
		dbgImage.assign( n * 3, 0 );
		for ( size_t i = 0; i < n; ++i )
		{
			unsigned char* px = &dbgImage[i * 3];
			if ( wall[i] ) px[0] = px[1] = px[2] = 150;
			if ( !front.empty() && front[i] ) { px[0] = 200; px[1] = 0; px[2] = 200; }
			if ( recessed[i] ) { px[0] = 0; px[1] = 170; px[2] = 0; }
			if ( dark[i] ) { px[0] = 40; px[1] = 90; px[2] = 255; }
			if ( candidate[i] && !dark[i] && !recessed[i] ) { px[0] = 220; px[1] = 40; px[2] = 40; }
			if ( ( dark[i] || recessed[i] ) && !candidate[i] ) { px[0] = 150; px[1] = 60; px[2] = 200; } // dark or recessed but not a candidate (something in front, or at the edge)
			if ( !extent[i] && px[0] == 0 && px[1] == 0 && px[2] == 0 ) px[0] = px[1] = px[2] = 25;
		}
		for ( int x = 0; x < cols; ++x )
		{
			const int g = groundRow[static_cast<size_t>( x )];
			if ( g >= 0 && g < rows ) { unsigned char* px = &dbgImage[( static_cast<size_t>( g ) * cols + x ) * 3]; px[0] = 255; px[1] = 230; px[2] = 0; }
		}
	}
#endif
	// ---- the openings: connected patches of a window's or door's size and shape ----
	std::vector<int> patch( n, 0 );
	int patches = 0;
	const int    minCells = cellsOf( minSize );
	const size_t wideMax  = static_cast<size_t>( cellsOf( maxWidth ) );
	const size_t tallMax  = static_cast<size_t>( cellsOf( maxHeight ) );
	// (slenderMaxHeight: a slender opening - at most 0.6 of its height wide - may be this tall: a church's lancets and its great west
	// window, 6 to 9 m; a wide patch that tall is floors joined and is still cut)
	const size_t slenderMax = slenderMaxHeight > maxHeight ? static_cast<size_t>( cellsOf( slenderMaxHeight ) ) : tallMax;
	auto tooTall = [&]( size_t w, size_t h ) { return h > tallMax && !( h <= slenderMax && w * 5 <= h * 3 ); };
	// the bottom of the wall along its length, for telling doors (reach the ground) from windows
	std::vector<int> bottomRow( static_cast<size_t>( cols ), rows );
	for ( int x = 0; x < cols; ++x )
	{
		for ( int y = 0; y < rows; ++y )
		{
			if ( extent[static_cast<size_t>( y ) * cols + x] ) { bottomRow[static_cast<size_t>( x )] = y; break; }
		}
	}
	// every patch (and the shopfront cut from one too tall to be an opening)
	std::vector<std::pair<std::vector<size_t>, int>> pending; // members, times cut
	std::vector<Opening> atGridEdge; // doorways with wall on one side only, where the grid ends
	for ( size_t start = 0; start < n; ++start )
	{
		if ( patch[start] || !candidate[start] ) continue;
		++patches;
		std::vector<size_t> members;
		std::vector<size_t> stack( 1, start );
		patch[start] = patches;
		while ( !stack.empty() )
		{
			const size_t i = stack.back(); stack.pop_back();
			members.push_back( i );
			const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
			const size_t next[4] = { i - 1, i + 1, i - cols, i + cols };
			const bool ok[4] = { x > 0, x + 1 < cols, y > 0, y + 1 < rows };
			for ( int k = 0; k < 4; ++k )
			{
				if ( ok[k] && !patch[next[k]] && candidate[next[k]] )
				{
					patch[next[k]] = patches;
					stack.push_back( next[k] );
				}
			}
		}
		if ( members.size() >= static_cast<size_t>( minCells * minCells ) ) pending.push_back( { std::move( members ), 0 } );
	}
	while ( !pending.empty() )
	{
		std::vector<size_t> members = std::move( pending.back().first );
		const int cuts = pending.back().second;
		pending.pop_back();
		int minX = cols, maxX = -1, minY = rows, maxY = -1;
		for ( size_t i : members )
		{
			const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
			minX = std::min( minX, x ); maxX = std::max( maxX, x ); minY = std::min( minY, y ); maxY = std::max( maxY, y );
		}
#ifdef RT_FULL
		if ( !dbgImage.empty() )
			fprintf( stderr, "WALLDBG patch x %d..%d y %d..%d (%.2f x %.2f m, %zu cells, cuts %d)\n", minX, maxX, minY, maxY,
			         ( maxX - minX + 1 ) * cellSize / metre, ( maxY - minY + 1 ) * cellSize / metre, members.size(), cuts );
#endif
		// taller than any opening: first the thin links are cut - the shadow of a ledge or a string
		// course, a drainpipe, a railing, up to a quarter of a metre thick - that join a whole wall's
		// windows, doors and the eave line into one patch. What is left of each piece is taken again
		// (and a ragged patch of any height - under 55 % of its box filled: a window joined by a thin dark link to the
		// shadow of a sign or a ledge beside it - is cut the same way, and taken when it comes apart)
		const bool tallPatch = tooTall( static_cast<size_t>( maxX - minX + 1 ), static_cast<size_t>( maxY - minY + 1 ) );
		const bool ragged    = !tallPatch && members.size() * 100 < static_cast<size_t>( maxX - minX + 1 ) * static_cast<size_t>( maxY - minY + 1 ) * 55;
		if ( cuts == 0 && ( tallPatch || ragged ) )
		{
			const int bw = maxX - minX + 3, bh = maxY - minY + 3; // the patch's box, with a border
			const size_t bn = static_cast<size_t>( bw ) * bh;
			auto local = [&]( size_t i ) { return static_cast<size_t>( static_cast<int>( i / cols ) - minY + 1 ) * bw + static_cast<size_t>( static_cast<int>( i % cols ) - minX + 1 ); };
			std::vector<unsigned char> inPatch( bn, 0 );
			for ( size_t i : members ) inPatch[local( i )] = 1;
			std::vector<unsigned char> core = inPatch;
			const int thin = cellsOf( 0.125 );
			for ( int k = 0; k < thin; ++k ) erode( core, bw, bh );
			// every core piece, grown back over the patch by as much as was eroded
			std::vector<int> owner( bn, 0 );
			int pieces = 0;
			std::vector<size_t> front;
			for ( size_t s = 0; s < bn; ++s )
			{
				if ( !core[s] || owner[s] ) continue;
				++pieces;
				std::vector<size_t> stack( 1, s );
				owner[s] = pieces;
				while ( !stack.empty() )
				{
					const size_t i = stack.back(); stack.pop_back();
					front.push_back( i );
					const size_t next[4] = { i - 1, i + 1, i - bw, i + bw }; // the border keeps these in the box
					for ( size_t j : next ) if ( core[j] && !owner[j] ) { owner[j] = pieces; stack.push_back( j ); }
				}
			}
			for ( int k = 0; k < thin && !front.empty(); ++k )
			{
				std::vector<size_t> grown;
				for ( size_t i : front )
				{
					const size_t next[8] = { i - 1, i + 1, i - bw, i + bw, i - bw - 1, i - bw + 1, i + bw - 1, i + bw + 1 };
					for ( size_t j : next ) if ( inPatch[j] && !owner[j] ) { owner[j] = owner[i]; grown.push_back( j ); }
				}
				front.swap( grown );
			}
			if ( pieces >= 2 )
			{
				std::vector<std::vector<size_t>> parts( static_cast<size_t>( pieces ) + 1 );
				for ( size_t i : members ) if ( owner[local( i )] ) parts[static_cast<size_t>( owner[local( i )] )].push_back( i );
				// taken when it really came apart: most of the patch is now in pieces no taller than an
				// opening (a shopfront joined to the floors above by a broad set-back strip is not
				// parted by cutting thin links; the floors are found below)
				size_t stillTall = 0;
				for ( const std::vector<size_t>& part : parts )
				{
					if ( part.empty() ) continue;
					int y0 = rows, y1 = -1, x0 = cols, x1 = -1;
					for ( size_t i : part )
					{
						const int y = static_cast<int>( i / cols ), x = static_cast<int>( i % cols );
						y0 = std::min( y0, y ); y1 = std::max( y1, y ); x0 = std::min( x0, x ); x1 = std::max( x1, x );
					}
					if ( tooTall( static_cast<size_t>( x1 - x0 + 1 ), static_cast<size_t>( y1 - y0 + 1 ) ) ) stillTall += part.size();
				}
				if ( stillTall * 2 <= members.size() || ragged )
				{
					for ( std::vector<size_t>& part : parts )
					{
						if ( part.size() >= static_cast<size_t>( minCells * minCells ) ) pending.push_back( { std::move( part ), 3 } );
					}
					continue;
				}
			}
		}
		// still taller than any opening: a set-back strip running up the wall (the joint between two
		// shophouses) joins a shopfront to the windows above it. The floors are the rows where most
		// of its cells lie; the one on the ground is taken on its own, as the shopfront
		if ( ( cuts == 0 || cuts == 3 ) && tooTall( static_cast<size_t>( maxX - minX + 1 ), static_cast<size_t>( maxY - minY + 1 ) ) )
		{
			std::vector<int> perRow( static_cast<size_t>( maxY - minY + 1 ), 0 ), openRow( perRow.size(), 0 );
			for ( size_t i : members )
			{
				const size_t k = static_cast<size_t>( static_cast<int>( i / cols ) - minY );
				++perRow[k];
				if ( !recessed[i] || dark[i] ) ++openRow[k];
			}
			auto bandsOf = [&]( const std::vector<int>& profile )
			{
				std::vector<std::pair<int, int>> bands;
				const int widest = *std::max_element( profile.begin(), profile.end() );
				if ( widest <= 0 ) return bands;
				int startY = -1;
				for ( size_t k = 0; k <= profile.size(); ++k )
				{
					const bool on = ( k < profile.size() ) && ( profile[k] * 3 >= widest );
					if ( on && startY < 0 ) startY = static_cast<int>( k );
					if ( !on && startY >= 0 ) { bands.push_back( { minY + startY, minY + static_cast<int>( k ) - 1 } ); startY = -1; }
				}
				return bands;
			};
			std::vector<std::pair<int, int>> bands = bandsOf( perRow );
			// one band from top to bottom: two windows one above the other joined by a set-back spandrel panel as wide
			// as they are (recessed, but not dark or open): the floors are where the open and dark cells lie
			if ( bands.size() == 1 && bands[0].first == minY && bands[0].second == maxY )
			{
				const std::vector<std::pair<int, int>> open = bandsOf( openRow );
				if ( open.size() >= 2 ) bands = open;
			}
			if ( bands.size() >= 2 || ( bands.size() == 1 && ( bands[0].first > minY || bands[0].second < maxY ) ) )
			{
				int lowGround = rows;
				for ( int x = minX; x <= maxX; ++x ) lowGround = std::min( lowGround, groundRow[static_cast<size_t>( x )] );
				std::vector<unsigned char> taken( members.size(), 0 );
				for ( const auto& band : bands )
				{
					const bool ground = ( band.first <= lowGround + cellsOf( 0.4 ) );
					std::vector<size_t> part;
					for ( size_t k = 0; k < members.size(); ++k )
					{
						const int y = static_cast<int>( members[k] / cols );
						if ( y >= band.first && y <= band.second ) { part.push_back( members[k] ); taken[k] = 1; }
					}
					// the floors above: a row of windows joined by a ledge's shadow or a drainpipe to
					// something tall is split up below like any other patch
					if ( part.size() >= static_cast<size_t>( minCells * minCells ) ) pending.push_back( { std::move( part ), ground ? 1 : 2 } );
				}
				// what lies between the floors is not thrown away: a window strip narrower than a third of the shopfronts
				// below it (one shop's windows over a whole row of shops) is a patch of its own, piece by piece
				{
					std::vector<size_t> rest;
					for ( size_t k = 0; k < members.size(); ++k ) if ( !taken[k] ) rest.push_back( members[k] );
					if ( rest.size() >= static_cast<size_t>( minCells * minCells ) )
					{
						std::sort( rest.begin(), rest.end() );
						std::vector<unsigned char> used( rest.size(), 0 );
						auto indexOf = [&]( size_t cell ) -> long
						{
							const auto it = std::lower_bound( rest.begin(), rest.end(), cell );
							return ( it != rest.end() && *it == cell ) ? static_cast<long>( it - rest.begin() ) : -1;
						};
						for ( size_t k = 0; k < rest.size(); ++k )
						{
							if ( used[k] ) continue;
							std::vector<size_t> piece, stack( 1, k );
							used[k] = 1;
							while ( !stack.empty() )
							{
								const size_t j = stack.back();
								stack.pop_back();
								const size_t i = rest[j];
								piece.push_back( i );
								const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
								const size_t next[4] = { i - 1, i + 1, i - cols, i + cols };
								const bool ok[4] = { x > 0, x + 1 < cols, y > 0, y + 1 < rows };
								for ( int q = 0; q < 4; ++q )
								{
									if ( !ok[q] ) continue;
									const long m = indexOf( next[q] );
									if ( m >= 0 && !used[static_cast<size_t>( m )] ) { used[static_cast<size_t>( m )] = 1; stack.push_back( static_cast<size_t>( m ) ); }
								}
							}
							if ( piece.size() >= static_cast<size_t>( minCells * minCells ) ) pending.push_back( { std::move( piece ), 2 } );
						}
					}
				}
				continue;
			}
		}
		// two windows side by side with a sliver of wall between them come as one patch: split it
		// where few of its cells lie in a column (under a third of the fullest one). Shopfronts side
		// by side are parted by piers set back behind the wall above (a five-foot way, an arcade):
		// the piers are seen as recessed just like the shopfronts, but the shopfronts are open or
		// dark and the piers are not - so a piece still wider than any opening is split again,
		// counting open and dark cells only
		std::vector<int> columns( static_cast<size_t>( maxX - minX + 1 ), 0 ), openColumns( columns.size(), 0 );
		for ( size_t i : members )
		{
			const size_t k = static_cast<size_t>( static_cast<int>( i % cols ) - minX );
			++columns[k];
			if ( !recessed[i] || dark[i] ) ++openColumns[k];
		}
		auto splitColumns = [&]( const std::vector<int>& profile )
		{
			std::vector<std::pair<int, int>> ranges; // column ranges
			const int fullest = *std::max_element( profile.begin(), profile.end() );
			if ( fullest <= 0 ) return ranges;
			// (joinTestC: a column the joining test (c) found a pier in - its strip kept apart - over half of the patch's rows is a cut too: at
			// 0.125 m cells a 0.22 m pier's cells read dark in a few rows and join the panes there)
			std::vector<unsigned char> cut( profile.size(), 0 );
			if ( !pierC.empty() )
				for ( size_t k = 0; k < profile.size(); ++k )
				{
					int marked = 0;
					for ( int y = minY; y <= maxY; ++y ) marked += pierC[static_cast<size_t>( y ) * cols + minX + static_cast<int>( k )] ? 1 : 0;
					cut[k] = marked * 2 >= maxY - minY + 1 ? 1 : 0;
				}
			int startX = -1;
			for ( size_t k = 0; k <= profile.size(); ++k )
			{
				const bool on = ( k < profile.size() ) && ( profile[k] * 3 >= fullest ) && !cut[k];
				if ( on && startX < 0 ) startX = static_cast<int>( k );
				if ( !on && startX >= 0 ) { ranges.push_back( { minX + startX, minX + static_cast<int>( k ) - 1 } ); startX = -1; }
			}
			// the panes of one window parted by a mullion or a glazing bar (a sliver under 30 cm) are one window: a
			// pair of louvre panes 30 cm wide each would otherwise be two slots too narrow to count (the shophouses of
			// Sample-Layout). Two windows have at least 30 cm of wall between them
			const int barMax = cellsOf( 0.3 ) - 1;
			for ( size_t k = 1; k < ranges.size(); )
			{
				const int gap = ranges[k].first - ranges[k - 1].second - 1;
				// (pierGuard, the shared joining guard of 25 Nov 2026: a gap with a pier standing in it - light wall in 80 % of the patch's
				// height - is two windows, not one window's mullion)
				bool pier = false;
				if ( pierGuard && gap >= 1 )
				{
					// (a gap of one cell or more - 0.15 m or more of wall, with the mixed cells either side - in which wall stands at 80 % of
					// the height steps, one cell each: a step is wall when any of the gap's cells at that height is light wall)
					size_t steps = 0, walled = 0;
					for ( int y = minY; y <= maxY; ++y )
					{
						++steps;
						for ( int x = ranges[k - 1].second + 1; x < ranges[k].first; ++x ) if ( lightWall[static_cast<size_t>( y ) * cols + x] ) { ++walled; break; }
					}
					pier = steps > 0 && walled * 5 >= steps * 4;
				}
				// (joinTestC: the joining test (c) on the two ranges, each over the rows its own cells take)
				if ( ( stagesC & 2 ) && gap >= 1 && gap <= barMax )
				{
					int y0a = rows, y1a = -1, y0b = rows, y1b = -1;
					for ( size_t i : members )
					{
						const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
						if ( x >= ranges[k - 1].first && x <= ranges[k - 1].second ) { y0a = std::min( y0a, y ); y1a = std::max( y1a, y ); }
						if ( x >= ranges[k].first && x <= ranges[k].second ) { y0b = std::min( y0b, y ); y1b = std::max( y1b, y ); }
					}
					char why[256];
					if ( y1a >= y0a && y1b >= y0b )
						pier = PiecesApart( wall, depth, bright, cols, rows, cellSize, unit, ranges[k - 1].first * cellSize, ( ranges[k - 1].second + 1.0 ) * cellSize, y0a * cellSize, ( y1a + 1.0 ) * cellSize,
						                    ranges[k].first * cellSize, ( ranges[k].second + 1.0 ) * cellSize, y0b * cellSize, ( y1b + 1.0 ) * cellSize, false, why, sizeof( why ) );
					if ( joinDebug ) std::fprintf( stderr, "JOINC columns %d-%d | %d-%d: %s\n", ranges[k - 1].first, ranges[k - 1].second, ranges[k].first, ranges[k].second, why );
				}
				if ( gap <= barMax && !pier && static_cast<size_t>( ranges[k].second - ranges[k - 1].first + 1 ) <= wideMax )
				{
					ranges[k - 1].second = ranges[k].second;
					ranges.erase( ranges.begin() + static_cast<long>( k ) );
				}
				else ++k;
			}
			return ranges;
		};
		std::vector<std::pair<int, int>> pieces = splitColumns( columns );
		bool tooWide = false;
		for ( const auto& pc : pieces ) tooWide = tooWide || static_cast<size_t>( pc.second - pc.first + 1 ) > wideMax;
		if ( tooWide )
		{
			std::vector<std::pair<int, int>> again = splitColumns( openColumns );
			if ( !again.empty() ) pieces = again;
		}
		for ( const auto& piece : pieces )
		{
			int pMinY = rows, pMaxY = -1;
			std::vector<size_t> part;
			size_t pFront = 0, pDark = 0, pRecessed = 0;
			for ( size_t i : members )
			{
				const int x = static_cast<int>( i % cols );
				if ( x < piece.first || x > piece.second ) continue;
				part.push_back( i );
				const int y = static_cast<int>( i / cols );
				pMinY = std::min( pMinY, y ); pMaxY = std::max( pMaxY, y );
				if ( !front.empty() && front[i] ) ++pFront;
				pDark += dark[i];
				pRecessed += recessed[i];
			}
			if ( part.empty() ) continue;
			const int pMinX = piece.first, pMaxX = piece.second;
			const size_t w = static_cast<size_t>( pMaxX - pMinX + 1 ), hgt = static_cast<size_t>( pMaxY - pMinY + 1 );
#ifdef RT_FULL
			// the harness picture: a piece turned down gets a dotted box in a colour for the reason
			auto reject = [&]( int reason )
			{
				if ( dbgImage.empty() ) return;
				static const unsigned char colours[][3] = { { 120, 0, 0 }, { 255, 120, 0 }, { 255, 0, 255 }, { 0, 200, 200 }, { 255, 255, 0 }, { 255, 255, 255 }, { 255, 128, 128 }, { 128, 128, 255 } };
				const unsigned char* c = colours[reason % 8];
				for ( int x = pMinX; x <= pMaxX; x += 2 )
					for ( int y : { pMinY, pMaxY } ) { unsigned char* px = &dbgImage[( static_cast<size_t>( y ) * cols + x ) * 3]; px[0] = c[0]; px[1] = c[1]; px[2] = c[2]; }
				for ( int y = pMinY; y <= pMaxY; y += 2 )
					for ( int x : { pMinX, pMaxX } ) { unsigned char* px = &dbgImage[( static_cast<size_t>( y ) * cols + x ) * 3]; px[0] = c[0]; px[1] = c[1]; px[2] = c[2]; }
				fprintf( stderr, "WALLDBG piece x %d..%d y %d..%d (%.2f x %.2f m) turned down: %s\n", pMinX, pMaxX, pMinY, pMaxY, w * cellSize / metre, hgt * cellSize / metre,
				         reason == 0 ? "size" : reason == 1 ? "fill" : reason == 2 ? "front" : reason == 3 ? "shape" : reason == 4 ? "no wall beside" : reason == 5 ? "eave" : reason == 6 ? "too low or narrow" : "slot" );
			};
#else
			auto reject = []( int ) {};
#endif
			if ( static_cast<int>( w ) < minCells || static_cast<int>( hgt ) < minCells || w > wideMax || tooTall( w, hgt ) ) { reject( 0 ); continue; }
			const double fill = static_cast<double>( part.size() ) / static_cast<double>( w * hgt );
			if ( fill < 0.55 ) { reject( 1 ); continue; }                      // a ragged patch, not an opening
			if ( pFront > part.size() / 2 ) { reject( 2 ); continue; }         // mostly hidden by something in front: the wall is just unseen
			// a sliver or a band (a shadow under a ledge) is not an opening - but a strip window (a
			// ribbon of glass along a floor) is: up to five times as wide as tall when it is dark
			// glass at least 1.2 m tall
			{
				const bool ribbon = ( pDark * 2 >= part.size() ) && static_cast<double>( hgt ) * cellSize >= 1.2 * metre && w <= hgt * 5;
				if ( hgt * 2 > w * 9 || ( w > hgt * 3 && !ribbon ) ) { reject( 3 ); continue; }
			}
			// an opening has wall on both sides (or something in front hiding it): a gap at the end of
			// a wall, or between two wings, is not an opening. Found only by being empty (no dark
			// glass, nothing seen behind), it needs wall on most of its height; otherwise on a third
			bool pastGridEdge = false; // wall on one side, the grid (the outline) ends on the other
#ifdef RT_FULL
			double ringSolid = -1.0;
#endif
			{
				const bool onlyEmpty = ( pDark + pRecessed ) * 3 < part.size();
				int groundHere = rows;
				for ( int x = pMinX; x <= pMaxX; ++x ) groundHere = std::min( groundHere, groundRow[static_cast<size_t>( x )] );
				const bool emptyDoor = onlyEmpty && pMinY <= groundHere + cellsOf( 0.4 );
				// the wall is looked for from 0.1 to 0.5 m out: an arcade's pillars can be thin
				auto wallBeside = [&]( int from, int step ) -> bool
				{
					const int span = pMaxY - pMinY + 1;
					for ( int k = cellsOf( 0.2 ); k <= cellsOf( 0.4 ); ++k )
					{
						const int x = from + step * k;
						// past the end of the grid (the outline edge ended before the wall did): only a
						// clearly dark or recessed window is given the benefit of the doubt
						if ( x < 0 || x >= cols )
						{
							if ( pDark * 3 >= part.size() ) return true;
							// or a window that clearly sits back, at least a metre wide, off the ground
							if ( pRecessed * 3 >= part.size() * 2 && static_cast<double>( w ) * cellSize >= 1.0 * metre
							     && pMinY > groundHere + cellsOf( 0.4 ) )
								return true;
							pastGridEdge = true;
							return false;
						}
						int on = 0, onLow = 0;
						const int lowTop = pMinY + span / 2;
						for ( int y = pMinY; y <= pMaxY; ++y )
						{
							const size_t i = static_cast<size_t>( y ) * cols + x;
							const int v = ( seen[i] || ( !front.empty() && front[i] ) ) ? 1 : 0;
							on += v;
							if ( y < lowTop ) onLow += v;
						}
						// an empty doorway stands between piers that reach the ground; an empty stretch
						// under a wall whose foot was not scanned has none
						const bool lowOk = !emptyDoor || onLow * 2 >= ( lowTop - pMinY );
						if ( lowOk && ( onlyEmpty ? ( on * 2 >= span ) : ( on * 3 >= span ) ) ) return true;
					}
					return false;
				};
				const bool leftOk = wallBeside( pMinX, -1 ), rightOk = wallBeside( pMaxX, +1 );
				if ( !leftOk || !rightOk )
				{
					// the shopfront at the very end of the outline: kept aside, and taken when it lines up
					// with the doors of the same wall (below)
					if ( !( pastGridEdge && ( leftOk || rightOk ) ) ) { reject( 4 ); continue; }
				}
				else
				{
					pastGridEdge = false;
				}
				// it also needs the wall round it seen solidly: on a wall caught at a grazing angle (the back of a block seen
				// from the next street, 20 points a square metre in stripes) a hole in the points is no window, and a few
				// points behind the plane no glass. The wall from 0.2 to 0.6 m beside it, on both sides, and above it: at
				// least 60 % solid for an opening found only by being empty, 35 % for one that is dark or sits back
				{
					size_t cells = 0, solidCells = 0;
					for ( int k = cellsOf( 0.2 ); k <= cellsOf( 0.6 ); ++k )
					{
						for ( int y = pMinY; y <= pMaxY; ++y )
						{
							for ( int x : { pMinX - k, pMaxX + k } )
							{
								if ( x < 0 || x >= cols ) continue;
								++cells;
								solidCells += solid[static_cast<size_t>( y ) * cols + x] ? 1 : 0;
							}
						}
						const int y = pMaxY + k;
						if ( y < rows )
							for ( int x = pMinX; x <= pMaxX; ++x ) { ++cells; solidCells += solid[static_cast<size_t>( y ) * cols + x] ? 1 : 0; }
					}
					if ( cells > 0 && solidCells * 100 < cells * ( onlyEmpty ? 60 : 35 ) ) { reject( 4 ); continue; }
#ifdef RT_FULL
					ringSolid = cells > 0 ? static_cast<double>( solidCells ) / cells : -1.0;
#endif
				}
			}
			// not the shadow under the eave: an opening stays well below the top of the wall
			int highest = -1;
			for ( int x = pMinX; x <= pMaxX; ++x ) highest = std::max( highest, topRow[static_cast<size_t>( x )] );
			if ( pMaxY >= highest - cellsOf( 0.6 ) ) { reject( 5 ); continue; }
			Opening o;
			o.width    = w * cellSize;
			o.height   = hgt * cellSize;
			o.dark     = ( pDark >= part.size() / 3 );
			o.recessed = ( pRecessed >= part.size() / 3 );
			// a door: the patch reaches (nearly) the bottom of the wall
			int lowest = rows;
			for ( int x = pMinX; x <= pMaxX; ++x ) lowest = std::min( lowest, groundRow[static_cast<size_t>( x )] );
			o.door = ( pMinY <= lowest + cellsOf( 0.4 ) );
			// (and a tall one - 2 m or more - starting a little higher: a doorway up a step, a gated doorway with a low sill; St
			// Peter's eight gated round-headed doorways sit 0.4-0.5 m up)
			if ( !o.door && tallDoorSill > 0.4 && static_cast<double>( hgt ) * cellSize >= 2.0 * metre && pMinY <= lowest + cellsOf( tallDoorSill ) ) o.door = true;
			// a shopfront or doorway behind a car (or a van) parked in front of it: what was seen of it ends
			// half a metre above the car's roof, so it came out as a window sitting on the car (the TSS
			// indoor/outdoor scan). When the wall from the ground line up to it is hidden by something in
			// front and hardly any wall shows there, it runs on down behind it to the ground: a door
			// Only behind something of a car's height (its top 1.2 to 2.6 m up: a hedge, a railing or a low garden
			// wall in front of a window is lower), with at least a metre of the opening seen above it - or, for an
			// opening at least 2 m tall that starts within 1.2 m of the ground (a shopfront behind the raised step of
			// a five-foot way: the TSS indoor/outdoor scan), behind anything: no window is that tall and that low.
			int behindDown = -1;
			if ( !o.door && !front.empty() && static_cast<double>( w ) * cellSize >= 2.0 * metre && pMinY - lowest <= cellsOf( 2.6 )
			     && static_cast<double>( hgt ) * cellSize >= 1.0 * metre && static_cast<size_t>( pMaxY - lowest + 1 ) <= tallMax )
			{
				size_t total = 0, hidden = 0, visible = 0, under = 0, underHidden = 0;
				int    frontTop = -1; // the top of what stands in front
				for ( int x = pMinX; x <= pMaxX; ++x )
				{
					for ( int y = std::max( 0, groundRow[static_cast<size_t>( x )] ); y < pMinY; ++y )
					{
						const size_t i = static_cast<size_t>( y ) * cols + x;
						const bool   h = front[i] || nearFront[i];
						++total;
						hidden += h ? 1 : 0;
						visible += ( !h && solid[i] ) ? 1 : 0;
						if ( front[i] ) frontTop = std::max( frontTop, y );
						if ( y >= pMinY - cellsOf( 0.5 ) ) { ++under; underHidden += h ? 1 : 0; }
					}
				}
				const double frontHeight = frontTop >= 0 ? ( frontTop - lowest + 1 ) * cellSize : 0.0;
				const bool carInFront = frontHeight >= 1.2 * metre && frontHeight <= 2.6 * metre;
				const bool shopfront  = static_cast<double>( hgt ) * cellSize >= 2.0 * metre && pMinY - lowest <= cellsOf( 1.2 );
				if ( total > 0 && hidden * 10 >= total * 6 && visible * 10 < total * 3 && underHidden * 2 >= under && ( carInFront || shopfront ) )
				{
					o.door     = true;
					o.behind   = true;
					behindDown = lowest;
				}
			}
			// a window is at least 0.8 m tall, a door 1.2 m (smaller dark patches are vents, signs,
			// shadows, a bin by the wall)
			if ( static_cast<double>( behindDown >= 0 ? static_cast<size_t>( pMaxY - behindDown + 1 ) : hgt ) * cellSize < ( o.door ? 1.2 : 0.8 ) * metre ) { reject( 6 ); continue; }
			// a narrow one (under half a metre) is a tall slot window, not a door, and not a short gap
			if ( static_cast<double>( w ) * cellSize < 0.5 * metre && ( o.door || static_cast<double>( hgt ) * cellSize < 1.0 * metre ) ) { reject( 6 ); continue; }
			// a narrow, tall strip found only by being set back (not dark): the gap beside a stair
			// flight or a railing, a recess between two wings - a slot window is dark glass
			if ( !o.dark && !o.door && haveBright && static_cast<double>( w ) * cellSize < kSlotWidth * metre && hgt * 2 >= w * 5 ) { reject( 7 ); continue; }
			// Always a rectangle (square corners), arched or not: seeing an opening's exact shape
			// through a scan is unreliable, and a clean box is what the drawings want. The box is the
			// patch's extent after trimming thin stray edges (scan speckle), so noise does not make
			// it bigger than the window.
			int bx0 = pMinX, bx1 = pMaxX, by0 = pMinY, by1 = pMaxY;
			{
				std::vector<int> perCol( w, 0 ), perRow( hgt, 0 );
				for ( size_t i : part )
				{
					++perCol[static_cast<size_t>( static_cast<int>( i % cols ) - pMinX )];
					++perRow[static_cast<size_t>( static_cast<int>( i / cols ) - pMinY )];
				}
				const int colMax = *std::max_element( perCol.begin(), perCol.end() );
				const int rowMax = *std::max_element( perRow.begin(), perRow.end() );
				while ( bx0 < bx1 && perCol[static_cast<size_t>( bx0 - pMinX )] * 4 < colMax ) ++bx0;
				while ( bx1 > bx0 && perCol[static_cast<size_t>( bx1 - pMinX )] * 4 < colMax ) --bx1;
				while ( by1 > by0 && perRow[static_cast<size_t>( by1 - pMinY )] * 4 < rowMax ) --by1;
				// the bottom edge is kept for a door (it has to reach the ground)
				if ( !o.door )
				{
					while ( by0 < by1 && perRow[static_cast<size_t>( by0 - pMinY )] * 4 < rowMax ) ++by0;
				}
			}
			if ( behindDown >= 0 ) by0 = std::min( by0, behindDown ); // on down behind the car
			if ( bx1 - bx0 + 1 < minCells || by1 - by0 + 1 < minCells ) continue;
			{
				const double x0 = bx0, y0 = by0, x1 = bx1 + 1.0, y1 = by1 + 1.0;
				o.outline = { { x0 * cellSize, y0 * cellSize }, { x1 * cellSize, y0 * cellSize }, { x1 * cellSize, y1 * cellSize }, { x0 * cellSize, y1 * cellSize } };
				o.width   = ( x1 - x0 ) * cellSize;
				o.height  = ( y1 - y0 ) * cellSize;
			}
			if ( pastGridEdge )
			{
				if ( o.door ) atGridEdge.push_back( o );
				continue;
			}
#ifdef RT_FULL
			if ( !dbgImage.empty() ) fprintf( stderr, "WALLDBG   %s x %d..%d y %d..%d (%.2f x %.2f m)%s%s ring %.0f%% dark %.0f%% recessed %.0f%%\n", o.door ? "door" : "window", bx0, bx1, by0, by1, o.width / metre, o.height / metre, o.dark ? " dark" : "", o.recessed ? " recessed" : "", 100.0 * ringSolid, 100.0 * pDark / part.size(), 100.0 * pRecessed / part.size() );
#endif
			result.push_back( o );
		}
	}

	auto boxOf = [&]( const Opening& o, double& x0, double& x1, double& y0, double& y1 )
	{
		x0 = x1 = o.outline.front().x; y0 = y1 = o.outline.front().y;
		for ( const Point& p : o.outline ) { x0 = std::min( x0, p.x ); x1 = std::max( x1, p.x ); y0 = std::min( y0, p.y ); y1 = std::max( y1, p.y ); }
	};

	// ---- a doorway at the end of the grid (the outline stopped short of the wall's end, so the
	// pier beyond it is not in the grid) is taken when two or more doors of the same wall share
	// its foot and head within 0.3 m: shopfronts in a row ----
	for ( const Opening& e : atGridEdge )
	{
		double ex0, ex1, ey0, ey1;
		boxOf( e, ex0, ex1, ey0, ey1 );
		std::vector<double> widths;
		for ( const Opening& o : result )
		{
			if ( !o.door ) continue;
			double x0, x1, y0, y1;
			boxOf( o, x0, x1, y0, y1 );
			if ( std::fabs( y0 - ey0 ) <= 0.3 * metre && std::fabs( y1 - ey1 ) <= 0.3 * metre ) widths.push_back( x1 - x0 );
		}
		if ( widths.size() < 2 ) continue;
		// and about as wide as they are (a sliver at the end of the wall is not a shopfront)
		std::nth_element( widths.begin(), widths.begin() + static_cast<long>( widths.size() / 2 ), widths.end() );
		if ( ex1 - ex0 >= 0.6 * widths[widths.size() / 2] ) result.push_back( e );
	}

	// ---- the wall's light tone around each cell: the 85th percentile of the brightness within
	// 6 m sideways and 1.5 m up and down. The local average above is pulled down by big dark
	// openings (a shutter 4 to 8 m wide darkens its own surroundings); the light part is not ----
	const int blk = cellsOf( 0.5 );
	const int bc = ( cols + blk - 1 ) / blk, br = ( rows + blk - 1 ) / blk;
	std::vector<float> tone;
	if ( haveBright )
	{
		const int    bins = 64;
		std::vector<int> hist( static_cast<size_t>( bc ) * br * bins, 0 );
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( !extent[i] || !wall[i] || isNaN( bright[i] ) ) continue;
				const int b = std::min( bins - 1, std::max( 0, static_cast<int>( bright[i] / 256.0f * bins ) ) );
				++hist[( static_cast<size_t>( y / blk ) * bc + x / blk ) * bins + b];
			}
		}
		const int rxb = std::max( 1, cellsOf( 6.0 ) / blk ), ryb = std::max( 1, cellsOf( 1.5 ) / blk );
		// summed-area tables, one per brightness bin: any window's histogram in 4 look-ups per bin
		const size_t sw = static_cast<size_t>( bc ) + 1;
		std::vector<int> sat( sw * ( br + 1 ) * bins, 0 );
		for ( int by = 0; by < br; ++by )
		{
			for ( int bx = 0; bx < bc; ++bx )
			{
				const int* h = &hist[( static_cast<size_t>( by ) * bc + bx ) * bins];
				int* o = &sat[( ( by + 1 ) * sw + bx + 1 ) * bins];
				const int* up = &sat[( by * sw + bx + 1 ) * bins];
				const int* left = &sat[( ( by + 1 ) * sw + bx ) * bins];
				const int* diag = &sat[( by * sw + bx ) * bins];
				for ( int b = 0; b < bins; ++b ) o[b] = h[b] + up[b] + left[b] - diag[b];
			}
		}
		tone.assign( static_cast<size_t>( bc ) * br, std::numeric_limits<float>::quiet_NaN() );
		std::vector<int> sum( bins );
		for ( int by = 0; by < br; ++by )
		{
			const int y0 = std::max( 0, by - ryb ), y1 = std::min( br - 1, by + ryb ) + 1;
			for ( int bx = 0; bx < bc; ++bx )
			{
				const int x0 = std::max( 0, bx - rxb ), x1 = std::min( bc - 1, bx + rxb ) + 1;
				const int* a = &sat[( y1 * sw + x1 ) * bins];
				const int* b1 = &sat[( y0 * sw + x1 ) * bins];
				const int* c1 = &sat[( y1 * sw + x0 ) * bins];
				const int* d = &sat[( y0 * sw + x0 ) * bins];
				int total = 0;
				for ( int b = 0; b < bins; ++b ) { sum[b] = a[b] - b1[b] - c1[b] + d[b]; total += sum[b]; }
				if ( total < 50 ) continue;
				int acc = 0, b = 0;
				for ( ; b < bins; ++b ) { acc += sum[b]; if ( acc * 20 >= total * 17 ) break; }
				tone[static_cast<size_t>( by ) * bc + bx] = ( b + 0.5f ) * 256.0f / bins;
			}
		}
	}
	auto toneAt = [&]( int x, int y ) -> float { return tone.empty() ? std::numeric_limits<float>::quiet_NaN() : tone[static_cast<size_t>( y / blk ) * bc + x / blk]; };

	// ---- closed shutters and doors flush with the wall: a tall patch reaching the ground, much
	// darker than the wall's light tone, with light wall on both sides ----
	if ( haveBright )
	{
		// cells already in an opening are not looked at again
		std::vector<unsigned char> taken( n, 0 );
		for ( const Opening& o : result )
		{
			double x0, x1, y0, y1;
			boxOf( o, x0, x1, y0, y1 );
			for ( int y = std::max( 0, static_cast<int>( y0 / cellSize ) ); y < std::min( rows, static_cast<int>( std::ceil( y1 / cellSize ) ) ); ++y )
				for ( int x = std::max( 0, static_cast<int>( x0 / cellSize ) ); x < std::min( cols, static_cast<int>( std::ceil( x1 / cellSize ) ) ); ++x )
					taken[static_cast<size_t>( y ) * cols + x] = 1;
		}
		std::vector<unsigned char> flushDark( n, 0 );
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( !inside[i] || !solid[i] || isNaN( bright[i] ) || taken[i] ) continue;
				const float t = toneAt( x, y );
				if ( !isNaN( t ) && bright[i] < kShutterDark * t ) flushDark[i] = 1;
			}
		}
		// per column, the dark run up from the ground line (the light lines of a shutter's slats, up
		// to a quarter of a metre, do not end it)
		const int gapMax = cellsOf( 0.25 ), footSlack = cellsOf( 0.4 );
		std::vector<int> runTop( static_cast<size_t>( cols ), -1 ), runFoot( static_cast<size_t>( cols ), -1 );
		for ( int x = 0; x < cols; ++x )
		{
			const int g = std::max( 0, std::min( rows - 1, groundRow[static_cast<size_t>( x )] ) );
			int y = g;
			while ( y < rows && y <= g + footSlack && !flushDark[static_cast<size_t>( y ) * cols + x] ) ++y;
			if ( y >= rows || y > g + footSlack ) continue;
			runFoot[static_cast<size_t>( x )] = g;
			int top = y, gap = 0;
			for ( ++y; y < rows; ++y )
			{
				if ( flushDark[static_cast<size_t>( y ) * cols + x] ) { top = y; gap = 0; }
				else if ( ++gap > gapMax ) break;
			}
			runTop[static_cast<size_t>( x )] = top;
		}
		const int minRun = cellsOf( 2.0 );
		auto tall = [&]( int x ) { return runTop[static_cast<size_t>( x )] >= 0 && runTop[static_cast<size_t>( x )] - runFoot[static_cast<size_t>( x )] + 1 >= minRun; };
		for ( int x = 0; x < cols; )
		{
			if ( !tall( x ) ) { ++x; continue; }
			// columns side by side (a column or two missing is a seam in the shutter)
			int x1 = x, miss = 0;
			for ( int xx = x + 1; xx < cols; ++xx )
			{
				if ( tall( xx ) ) { x1 = xx; miss = 0; }
				else if ( ++miss > cellsOf( 0.25 ) ) break;
			}
			const int bx0 = x, bx1 = x1;
			x = x1 + 1;
			const int w = bx1 - bx0 + 1;
			const double wm = w * cellSize / metre;
			if ( wm < 1.5 || wm > maxWidth ) continue;
			// its top: the median of the runs' tops; its foot: the ground line
			std::vector<int> tops;
			int by0 = rows;
			for ( int xx = bx0; xx <= bx1; ++xx ) if ( tall( xx ) ) { tops.push_back( runTop[static_cast<size_t>( xx )] ); by0 = std::min( by0, runFoot[static_cast<size_t>( xx )] ); }
			if ( static_cast<int>( tops.size() ) * 5 < w * 4 ) continue; // most columns dark all the way up
			std::nth_element( tops.begin(), tops.begin() + static_cast<long>( tops.size() / 2 ), tops.end() );
			const int by1 = tops[tops.size() / 2];
			const int h = by1 - by0 + 1;
			const double hm = h * cellSize / metre;
			if ( hm < 2.0 || hm > maxHeight ) continue;
			// an even top: a shutter's head is straight (a dark tree trunk or a person is not)
			int even = 0;
			for ( int t : tops ) even += ( std::abs( t - by1 ) <= cellsOf( 0.3 ) ) ? 1 : 0;
			if ( even * 3 < static_cast<int>( tops.size() ) * 2 ) continue;
			// well below the top of the wall
			int highest = -1;
			for ( int xx = bx0; xx <= bx1; ++xx ) highest = std::max( highest, topRow[static_cast<size_t>( xx )] );
			if ( by1 >= highest - cellsOf( 0.6 ) ) continue;
			// light wall on both sides (the piers), over the lower two thirds - or the next opening
			// along (a shutter beside an open garage bay)
			auto lightBeside = [&]( int from, int step ) -> bool
			{
				int on = 0, all = 0;
				for ( int k = cellsOf( 0.2 ); k <= cellsOf( 0.6 ); ++k )
				{
					const int xx = from + step * k;
					if ( xx < 0 || xx >= cols ) return false;
					for ( int y = by0; y <= by0 + ( 2 * h ) / 3; ++y )
					{
						const size_t i = static_cast<size_t>( y ) * cols + xx;
						++all;
						const float t = toneAt( xx, y );
						if ( taken[i] || ( wall[i] && !isNaN( bright[i] ) && !isNaN( t ) && bright[i] >= 0.8f * t ) ) ++on;
					}
				}
				return all > 0 && on * 2 >= all;
			};
			if ( !lightBeside( bx0, -1 ) || !lightBeside( bx1, +1 ) ) continue;
			Opening o;
			o.door     = true;
			o.dark     = true;
			o.outline  = { { bx0 * cellSize, by0 * cellSize }, { ( bx1 + 1.0 ) * cellSize, by0 * cellSize },
			               { ( bx1 + 1.0 ) * cellSize, ( by1 + 1.0 ) * cellSize }, { bx0 * cellSize, ( by1 + 1.0 ) * cellSize } };
			o.width    = w * cellSize;
			o.height   = h * cellSize;
			result.push_back( o );
		}
	}

	// ---- the head of an open doorway: where the opening below is empty (nothing scanned in it),
	// rows at its top that stick out of the wall (a ledge or a canopy over the door) or are light
	// solid wall (the lintel set back over it) are not part of it - they were taken in for the dark
	// shadow under the ledge or for being set back. A dark fanlight or panel over a door stays ----
	for ( Opening& o : result )
	{
		if ( !o.door || !haveDepth ) continue;
		double x0, x1, y0, y1;
		boxOf( o, x0, x1, y0, y1 );
		const int c0 = std::max( 0, static_cast<int>( std::lround( x0 / cellSize ) ) ), c1 = std::min( cols - 1, static_cast<int>( std::lround( x1 / cellSize ) ) - 1 );
		const int r0 = std::max( 0, static_cast<int>( std::lround( y0 / cellSize ) ) ), r1 = std::min( rows - 1, static_cast<int>( std::lround( y1 / cellSize ) ) - 1 );
		if ( c1 - c0 < 2 || r1 - r0 < 4 ) continue;
		const int lowTop = r0 + ( 3 * ( r1 - r0 + 1 ) ) / 5;
		int lowSolid = 0;
		for ( int y = r0; y < lowTop; ++y ) for ( int x = c0; x <= c1; ++x ) lowSolid += solid[static_cast<size_t>( y ) * cols + x] ? 1 : 0;
		if ( lowSolid > 0.3 * ( lowTop - r0 ) * ( c1 - c0 + 1 ) ) continue; // seen solid (a shutter, a closed door): left alone
		auto rowIsWall = [&]( int y ) -> bool
		{
			int solidCells = 0, out = 0, light = 0, lit = 0;
			for ( int x = c0; x <= c1; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( !solid[i] ) continue;
				++solidCells;
				if ( !isNaN( depth[i] ) && depth[i] >= static_cast<float>( 0.1 * metre ) ) ++out;
				const float t = toneAt( x, y );
				if ( !isNaN( bright[i] ) && !isNaN( t ) ) { ++lit; if ( bright[i] >= 0.75f * t ) ++light; }
			}
			if ( solidCells < 0.6 * ( c1 - c0 + 1 ) ) return false;
			return out * 2 >= solidCells || ( lit > 0 && light * 2 >= lit );
		};
		int top = r1;
		while ( top > r0 && rowIsWall( top ) ) --top;
		// one dark row (the shadow right under the ledge) between wall rows goes with them
		while ( top - 1 > r0 && rowIsWall( top - 1 ) ) { --top; while ( top > r0 && rowIsWall( top ) ) --top; }
		const int cut = r1 - top;
		if ( cut == 0 || cut > 0.4 * ( r1 - r0 + 1 ) || ( top - r0 + 1 ) * cellSize < 1.8 * metre ) continue;
		const double ny1 = ( top + 1.0 ) * cellSize;
		o.outline = { { x0, y0 }, { x1, y0 }, { x1, ny1 }, { x0, ny1 } };
		o.height  = ny1 - y0;
	}

	// ---- one window in pieces: a wide pane with glazing bars comes out as boxes side by side, a
	// bar's width apart, at the same height. Windows under a quarter of a metre apart, sharing
	// most of their height, with no light wall between them, are one window (as long as it stays
	// within the widest). Doors are left alone: they stand between piers ----
	{
		const double gapMax = 0.25 * metre;
		for ( bool changed = true; changed; )
		{
			changed = false;
			for ( size_t a = 0; a < result.size() && !changed; ++a )
			{
				for ( size_t b = 0; b < result.size() && !changed; ++b )
				{
					if ( a == b || result[a].door || result[b].door ) continue;
					double ax0, ax1, ay0, ay1, bx0, bx1, by0, by1;
					boxOf( result[a], ax0, ax1, ay0, ay1 );
					boxOf( result[b], bx0, bx1, by0, by1 );
					if ( bx0 < ax0 || bx0 - ax1 > gapMax ) continue; // b starts just after a
					const double ha = ay1 - ay0, hb = by1 - by0;
					const double shared = std::min( ay1, by1 ) - std::max( ay0, by0 );
					if ( shared < 0.7 * std::min( ha, hb ) || std::min( ha, hb ) < 0.6 * std::max( ha, hb ) ) continue;
					const double x0 = ax0, x1 = std::max( ax1, bx1 ), y0 = std::min( ay0, by0 ), y1 = std::max( ay1, by1 );
					if ( x1 - x0 > maxWidth * metre ) continue;
					// (pierGuard: wall standing between them - light wall at 80 % of their shared height steps - keeps them two)
					if ( pierGuard )
					{
						const int r0 = std::max( 0, static_cast<int>( std::max( ay0, by0 ) / cellSize ) ), r1 = std::min( rows - 1, static_cast<int>( std::min( ay1, by1 ) / cellSize ) - 1 );
						const int c0 = std::max( 0, static_cast<int>( std::floor( ax1 / cellSize ) ) ), c1 = std::min( cols - 1, static_cast<int>( std::ceil( bx0 / cellSize ) ) - 1 );
						size_t steps = 0, walled = 0;
						for ( int y = r0; y <= r1 && c1 >= c0; ++y )
						{
							++steps;
							for ( int x = c0; x <= c1; ++x ) if ( lightWall[static_cast<size_t>( y ) * cols + x] ) { ++walled; break; }
						}
						if ( steps > 0 && walled * 5 >= steps * 4 ) continue;
					}
					// (joinTestC: the joining test (c) keeps them two)
					if ( stagesC & 4 )
					{
						char why[256];
						const bool apart = PiecesApart( wall, depth, bright, cols, rows, cellSize, unit, ax0, ax1, ay0, ay1, bx0, bx1, by0, by1, false, why, sizeof( why ) );
						if ( joinDebug ) std::fprintf( stderr, "JOINC panes %.2f-%.2f | %.2f-%.2f: %s\n", ax0 / metre, ax1 / metre, bx0 / metre, bx1 / metre, why );
						if ( apart ) continue;
					}
					// what lies between them has to be darker than the wall around: a pier between two
					// windows is as light as the wall, a glazing bar is not. Without colours nothing is joined
					double gapRatio = -1.0;
					if ( haveBright )
					{
						const int c0 = std::max( 0, static_cast<int>( std::floor( ax1 / cellSize ) ) - 1 ), c1 = std::min( cols - 1, static_cast<int>( std::ceil( bx0 / cellSize ) ) );
						const int r0 = std::max( 0, static_cast<int>( std::max( ay0, by0 ) / cellSize ) ), r1 = std::min( rows - 1, static_cast<int>( std::min( ay1, by1 ) / cellSize ) - 1 );
						std::vector<double> g, ref;
						for ( int y = r0; y <= r1; ++y )
						{
							for ( int x = c0; x <= c1; ++x )
							{
								const size_t i = static_cast<size_t>( y ) * cols + x;
								if ( !isNaN( bright[i] ) ) g.push_back( bright[i] );
								if ( !isNaN( localBright[i] ) ) ref.push_back( localBright[i] );
							}
						}
						if ( g.size() >= 3 && !ref.empty() )
						{
							std::nth_element( g.begin(), g.begin() + static_cast<long>( g.size() / 2 ), g.end() );
							std::nth_element( ref.begin(), ref.begin() + static_cast<long>( ref.size() / 2 ), ref.end() );
							gapRatio = g[g.size() / 2] / std::max( 1e-6, ref[ref.size() / 2] );
						}
					}
					if ( gapRatio < 0.0 || gapRatio > 1.0 ) continue;
					Opening m = result[a];
					m.dark     = result[a].dark || result[b].dark;
					m.recessed = result[a].recessed || result[b].recessed;
					m.outline  = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
					m.width    = x1 - x0;
					m.height   = y1 - y0;
					result[a]  = m;
					result.erase( result.begin() + static_cast<long>( b ) );
					changed = true;
				}
			}
		}
	}

	// ---- rows: windows on one floor share a sill and a head height, and the arches of an
	// arcade share their tops. Where three or more line up, each is squared to the row's median
	// (when it is within 0.3 m of it), so a row comes out as one clean line in the drawing ----
	auto median = []( std::vector<double> v ) { std::nth_element( v.begin(), v.begin() + v.size() / 2, v.end() ); return v[v.size() / 2]; };
	for ( int kind = 0; kind < 2; ++kind )
	{
		const bool doors = ( kind == 1 );
		std::vector<size_t> members;
		for ( size_t i = 0; i < result.size(); ++i ) if ( result[i].door == doors && result[i].outline.size() == 4 ) members.push_back( i );
		std::vector<bool> grouped( result.size(), false );
		for ( size_t a : members )
		{
			if ( grouped[a] ) continue;
			double ax0, ax1, ay0, ay1;
			boxOf( result[a], ax0, ax1, ay0, ay1 );
			std::vector<size_t> row;
			for ( size_t b : members )
			{
				if ( grouped[b] ) continue;
				double bx0, bx1, by0, by1;
				boxOf( result[b], bx0, bx1, by0, by1 );
				const double ha = ay1 - ay0, hb = by1 - by0;
				if ( std::fabs( ( ay0 + ay1 ) - ( by0 + by1 ) ) / 2.0 <= 0.5 * metre && hb >= 0.65 * ha && hb <= 1.0 / 0.65 * ha ) row.push_back( b );
			}
			for ( size_t b : row ) grouped[b] = true;
			if ( row.size() < 3 ) continue;
			std::vector<double> bottoms, tops;
			for ( size_t b : row ) { double x0, x1, y0, y1; boxOf( result[b], x0, x1, y0, y1 ); bottoms.push_back( y0 ); tops.push_back( y1 ); }
			const double bottom = median( bottoms ), top = median( tops );
			for ( size_t b : row )
			{
				double x0, x1, y0, y1;
				boxOf( result[b], x0, x1, y0, y1 );
				if ( !doors && std::fabs( y0 - bottom ) <= 0.3 * metre ) y0 = bottom; // a door keeps its foot on the ground
				if ( std::fabs( y1 - top ) <= 0.3 * metre ) y1 = top;
				result[b].outline = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
				result[b].height  = y1 - y0;
			}
		}
	}
#ifdef RT_FULL
	if ( !dbgImage.empty() )
	{
		static int dbgCount = 0;
		for ( const Opening& o : result )
		{
			double x0, x1, y0, y1;
			x0 = x1 = o.outline.front().x; y0 = y1 = o.outline.front().y;
			for ( const Point& p : o.outline ) { x0 = std::min( x0, p.x ); x1 = std::max( x1, p.x ); y0 = std::min( y0, p.y ); y1 = std::max( y1, p.y ); }
			const int cx0 = std::max( 0, static_cast<int>( x0 / cellSize ) ), cx1 = std::min( cols - 1, static_cast<int>( x1 / cellSize ) );
			const int cy0 = std::max( 0, static_cast<int>( y0 / cellSize ) ), cy1 = std::min( rows - 1, static_cast<int>( y1 / cellSize ) );
			for ( int x = cx0; x <= cx1; ++x )
				for ( int y : { cy0, cy1 } ) { unsigned char* px = &dbgImage[( static_cast<size_t>( y ) * cols + x ) * 3]; px[0] = 255; px[1] = o.door ? 150 : 255; px[2] = o.door ? 0 : 255; }
			for ( int y = cy0; y <= cy1; ++y )
				for ( int x : { cx0, cx1 } ) { unsigned char* px = &dbgImage[( static_cast<size_t>( y ) * cols + x ) * 3]; px[0] = 255; px[1] = o.door ? 150 : 255; px[2] = o.door ? 0 : 255; }
		}
		char path[1024];
		snprintf( path, sizeof( path ), "%s/wall_%03d.ppm", dbgDir, ++dbgCount );
		if ( FILE* f = fopen( path, "wb" ) )
		{
			fprintf( f, "P6\n%d %d\n255\n", cols, rows );
			for ( int y = rows - 1; y >= 0; --y ) fwrite( &dbgImage[static_cast<size_t>( y ) * cols * 3], 1, static_cast<size_t>( cols ) * 3, f );
			fclose( f );
		}
	}
#endif
	return result;
}

WallGrid BuildWallGrid( const std::vector<WallPoint>& points, double length, double height,
                        double cellSize, double unit, double margin, bool haveBrightness, bool banded )
{
	WallGrid g;
	g.cellSize = cellSize;
	const double metre = ( unit > 0.0 ) ? unit : 1.0;
	if ( cellSize <= 0.0 || length <= 0.0 || height <= 0.0 ) return g;
	const int cols = static_cast<int>( ( length + 2.0 * margin ) / cellSize ) + 1;
	const int rows = static_cast<int>( height / cellSize ) + 2;
	if ( cols < 5 || rows < 5 || static_cast<long long>( cols ) * rows > 4000000LL ) return g;
	const size_t n = static_cast<size_t>( cols ) * rows;

	// ---- the wall's surface, piece by piece: in each metre along the wall, the most common
	// distance from the outline edge (5 cm steps, within 2.5 m), from the body of the wall (not
	// the ground strip, not the cornice). Each metre's count is pooled with its neighbours' so a
	// metre that is mostly window still finds the wall; then a running median over five metres
	// keeps a lamp post or a tree trunk from pulling the surface out ----
	const double range = 2.5 * metre, bin = 0.05 * metre, seg = 1.0 * metre;
	const int    bins  = static_cast<int>( std::ceil( 2.0 * range / bin ) );
	const int    segs  = std::max( 1, static_cast<int>( std::ceil( ( length + 2.0 * margin ) / seg ) ) );
	const double hLow  = 0.3 * metre, hHigh = std::max( 1.5 * metre, height - 1.0 * metre );
	std::vector<int> hist( static_cast<size_t>( segs ) * bins, 0 );
	for ( const WallPoint& p : points )
	{
		if ( std::fabs( p.d ) >= range || p.h < hLow || p.h > hHigh ) continue;
		const int s = std::min( segs - 1, std::max( 0, static_cast<int>( ( p.u + margin ) / seg ) ) );
		const int b = std::min( bins - 1, std::max( 0, static_cast<int>( ( p.d + range ) / bin ) ) );
		++hist[static_cast<size_t>( s ) * bins + b];
	}
	std::vector<double> segSurface( static_cast<size_t>( segs ), std::numeric_limits<double>::quiet_NaN() );
	for ( int s = 0; s < segs; ++s )
	{
		int best = -1, bestCount = 0, total = 0;
		for ( int b = 0; b < bins; ++b )
		{
			// pooled over the metre and its two neighbours (the middle one counts double), and over
			// three 5 cm steps so a surface on a step boundary is not split in two
			int c = 0;
			for ( int ds = -1; ds <= 1; ++ds )
			{
				const int ss = s + ds;
				if ( ss < 0 || ss >= segs ) continue;
				for ( int db = -1; db <= 1; ++db )
				{
					const int bb = b + db;
					if ( bb < 0 || bb >= bins ) continue;
					c += hist[static_cast<size_t>( ss ) * bins + bb] * ( ds == 0 ? 2 : 1 );
				}
			}
			total += hist[static_cast<size_t>( s ) * bins + b];
			if ( c > bestCount ) { bestCount = c; best = b; }
		}
		if ( best >= 0 && total >= 20 ) segSurface[static_cast<size_t>( s )] = -range + ( best + 0.5 ) * bin;
	}
	{
		// running median over five metres
		std::vector<double> smooth = segSurface;
		for ( int s = 0; s < segs; ++s )
		{
			std::vector<double> v;
			for ( int ds = -2; ds <= 2; ++ds )
			{
				const int ss = s + ds;
				if ( ss >= 0 && ss < segs && !std::isnan( segSurface[static_cast<size_t>( ss )] ) ) v.push_back( segSurface[static_cast<size_t>( ss )] );
			}
			if ( v.empty() ) continue;
			std::nth_element( v.begin(), v.begin() + v.size() / 2, v.end() );
			smooth[static_cast<size_t>( s )] = v[v.size() / 2];
		}
		segSurface.swap( smooth );
		// metres with too few points: from the nearest ones on either side
		double last = std::numeric_limits<double>::quiet_NaN();
		for ( double& v : segSurface ) { if ( std::isnan( v ) ) v = last; else last = v; }
		last = std::numeric_limits<double>::quiet_NaN();
		for ( auto it = segSurface.rbegin(); it != segSurface.rend(); ++it ) { if ( std::isnan( *it ) ) *it = last; else last = *it; }
		for ( double& v : segSurface ) if ( std::isnan( v ) ) v = 0.0;
	}
	// per column, between the metres' centres
	g.surface.assign( static_cast<size_t>( cols ), 0.0 );
	for ( int x = 0; x < cols; ++x )
	{
		const double t  = ( x + 0.5 ) * cellSize / seg - 0.5; // in metres from the first metre's centre
		const int    s0 = std::min( segs - 1, std::max( 0, static_cast<int>( std::floor( t ) ) ) );
		const int    s1 = std::min( segs - 1, s0 + 1 );
		const double f  = std::min( 1.0, std::max( 0.0, t - s0 ) );
		g.surface[static_cast<size_t>( x )] = ( 1.0 - f ) * segSurface[static_cast<size_t>( s0 )] + f * segSurface[static_cast<size_t>( s1 )];
	}

	// (banded: a tower's or an upper floor's face standing back from the wall under it - 4 m bands from 0.3 m up, each band's most
	// common distance per metre pooled like the wall's; where a band stands 0.4 m or more behind the lowest band, its cells are
	// taken against its own surface, smoothed over five metres like the wall's; St Peter every-5th: the towers' upper faces over the
	// nave's main wall read as one set-back patch 16 m tall)
	const double bandH = 4.0 * metre;
	const int nBands = banded ? std::max( 1, static_cast<int>( std::ceil( ( hHigh - hLow ) / bandH ) ) ) : 1;
	std::vector<std::vector<double>> bandCol; // per band, per column (NaN: the wall's surface)
	if ( banded && nBands >= 2 )
	{
		std::vector<int> bh( static_cast<size_t>( nBands ) * segs * bins, 0 );
		for ( const WallPoint& p : points )
		{
			if ( std::fabs( p.d ) >= range || p.h < hLow || p.h > hHigh ) continue;
			const int bb = std::min( nBands - 1, static_cast<int>( ( p.h - hLow ) / bandH ) );
			const int s = std::min( segs - 1, std::max( 0, static_cast<int>( ( p.u + margin ) / seg ) ) );
			const int b = std::min( bins - 1, std::max( 0, static_cast<int>( ( p.d + range ) / bin ) ) );
			++bh[( static_cast<size_t>( bb ) * segs + s ) * bins + b];
		}
		const double nan = std::numeric_limits<double>::quiet_NaN();
		std::vector<std::vector<double>> bandSeg( static_cast<size_t>( nBands ), std::vector<double>( static_cast<size_t>( segs ), nan ) );
		for ( int bb = 0; bb < nBands; ++bb )
			for ( int s = 0; s < segs; ++s )
			{
				int best = -1, bestCount = 0, total = 0;
				for ( int b = 0; b < bins; ++b )
				{
					int c = 0;
					for ( int ds = -1; ds <= 1; ++ds )
						for ( int db = -1; db <= 1; ++db )
						{
							const int ss = s + ds, b2 = b + db;
							if ( ss >= 0 && ss < segs && b2 >= 0 && b2 < bins ) c += bh[( static_cast<size_t>( bb ) * segs + ss ) * bins + b2] * ( ds == 0 ? 2 : 1 );
						}
					total += bh[( static_cast<size_t>( bb ) * segs + s ) * bins + b];
					if ( c > bestCount ) { bestCount = c; best = b; }
				}
				if ( best >= 0 && total >= 20 ) bandSeg[static_cast<size_t>( bb )][static_cast<size_t>( s )] = -range + ( best + 0.5 ) * bin;
			}
		// (an upright face, not a roof sloping up behind the wall's top: points within 0.3 m of the band's distance in 5 of its 8 half
		// metres of height)
		std::vector<unsigned char> upright( static_cast<size_t>( nBands ) * segs, 0 );
		for ( const WallPoint& p : points )
		{
			if ( p.h < hLow || p.h > hHigh ) continue;
			const int bb = std::min( nBands - 1, static_cast<int>( ( p.h - hLow ) / bandH ) );
			const int s = std::min( segs - 1, std::max( 0, static_cast<int>( ( p.u + margin ) / seg ) ) );
			const double v = bandSeg[static_cast<size_t>( bb )][static_cast<size_t>( s )];
			if ( std::isnan( v ) || std::fabs( p.d - v ) > 0.3 * metre ) continue;
			const int half = std::min( 7, static_cast<int>( ( p.h - hLow - bb * bandH ) / ( 0.5 * metre ) ) );
			upright[static_cast<size_t>( bb ) * segs + s] |= static_cast<unsigned char>( 1u << half );
		}
		auto bits = []( unsigned char m ) { int c = 0; for ( ; m; m &= static_cast<unsigned char>( m - 1 ) ) ++c; return c; };
		// a band's own surface only where it stands 0.4 m or more behind the lowest band seen in that metre
		bandCol.assign( static_cast<size_t>( nBands ), std::vector<double>( static_cast<size_t>( cols ), nan ) );
		for ( int bb = 1; bb < nBands; ++bb )
		{
			std::vector<double> own( static_cast<size_t>( segs ), nan );
			for ( int s = 0; s < segs; ++s )
			{
				double low = nan;
				for ( int b0 = 0; b0 < bb && std::isnan( low ); ++b0 ) low = bandSeg[static_cast<size_t>( b0 )][static_cast<size_t>( s )];
				const double v = bandSeg[static_cast<size_t>( bb )][static_cast<size_t>( s )];
				if ( !std::isnan( low ) && !std::isnan( v ) && v <= low - 0.4 * metre && bits( upright[static_cast<size_t>( bb ) * segs + s] ) >= 5 )
					own[static_cast<size_t>( s )] = v;
			}
			// smoothed over five metres (the metres that have their own surface only)
			std::vector<double> smooth = own;
			for ( int s = 0; s < segs; ++s )
			{
				if ( std::isnan( own[static_cast<size_t>( s )] ) ) continue;
				std::vector<double> v;
				for ( int ds = -2; ds <= 2; ++ds ) { const int ss = s + ds; if ( ss >= 0 && ss < segs && !std::isnan( own[static_cast<size_t>( ss )] ) ) v.push_back( own[static_cast<size_t>( ss )] ); }
				std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( v.size() / 2 ), v.end() );
				smooth[static_cast<size_t>( s )] = v[v.size() / 2];
				++g.bandedMetres;
			}
			for ( int x = 0; x < cols; ++x )
			{
				const int s = std::min( segs - 1, std::max( 0, static_cast<int>( ( x + 0.5 ) * cellSize / seg ) ) );
				bandCol[static_cast<size_t>( bb )][static_cast<size_t>( x )] = smooth[static_cast<size_t>( s )];
			}
		}
	}
	auto surfaceAt = [&]( int cu, double h )
	{
		if ( !bandCol.empty() && h >= hLow )
		{
			const int bb = std::min( nBands - 1, static_cast<int>( ( h - hLow ) / bandH ) );
			const double v = bandCol[static_cast<size_t>( bb )][static_cast<size_t>( cu )];
			if ( !std::isnan( v ) ) return v;
		}
		return g.surface[static_cast<size_t>( cu )];
	};

	// ---- the grids, against that surface ----
	g.cols = cols;
	g.rows = rows;
	g.wall.assign( n, 0 );
	g.front.assign( n, 0 );
	// depth in 10 cm steps from 2.5 m behind the surface (an arcade's back wall, the room behind a
	// window) to 1 m in front of it
	const int depthBins = 35;
	std::vector<unsigned short> depthHist( n * depthBins, 0 );
	std::vector<float>          brightSum( n, 0.0f );
	std::vector<unsigned>       brightN( n, 0 );
	for ( const WallPoint& p : points )
	{
		const int cu = static_cast<int>( ( p.u + margin ) / cellSize ), cv = static_cast<int>( p.h / cellSize );
		if ( cu < 0 || cv < 0 || cu >= cols || cv >= rows ) continue;
		const size_t c  = static_cast<size_t>( cv ) * cols + cu;
		const double dd = ( p.d - surfaceAt( cu, p.h ) ) / metre;
		if ( std::fabs( dd ) <= 0.3 )                 g.wall[c] = 1;
		else if ( dd > 0.4 && dd < 2.0 )             g.front[c] = 1;
		if ( dd >= -2.5 && dd <= 1.0 )
		{
			++depthHist[c * depthBins + static_cast<size_t>( std::min( depthBins - 1, std::max( 0, static_cast<int>( ( dd + 2.5 ) / 0.1 ) ) ) )];
			if ( haveBrightness && !isNaN( p.bright ) && dd <= 0.4 ) { brightSum[c] += p.bright; ++brightN[c]; }
		}
	}
	g.depth.assign( n, std::numeric_limits<float>::quiet_NaN() );
	if ( haveBrightness ) g.bright.assign( n, std::numeric_limits<float>::quiet_NaN() );
	for ( size_t c = 0; c < n; ++c )
	{
		int top = -1; unsigned short topN = 0;
		for ( int h = 0; h < depthBins; ++h ) if ( depthHist[c * depthBins + h] > topN ) { topN = depthHist[c * depthBins + h]; top = h; }
		if ( top >= 0 ) g.depth[c] = static_cast<float>( ( -2.5 + ( top + 0.5 ) * 0.1 ) * metre );
		if ( haveBrightness && brightN[c] ) g.bright[c] = brightSum[c] / brightN[c];
	}
	return g;
}

std::vector<float> Roughness( const std::vector<float>& topZ, int cols, int rows, double cellSize )
{
	// Plane fits over the full 3 x 3 window and over the four 2 x 3 half windows
	// that contain the centre; the flattest fit wins. A roof ridge, a roof edge or
	// the step between two roofs is flat on one side, so it scores low, while a
	// tree canopy is bumpy whichever way it is cut.
	static const int windows[5][4] = { { -1, 1, -1, 1 },   // dx from, to, dy from, to
	                                   { -1, 0, -1, 1 },
	                                   { 0, 1, -1, 1 },
	                                   { -1, 1, -1, 0 },
	                                   { -1, 1, 0, 1 } };

	auto det3 = []( const double a[3][3] )
	{
		return a[0][0] * ( a[1][1] * a[2][2] - a[1][2] * a[2][1] )
		     - a[0][1] * ( a[1][0] * a[2][2] - a[1][2] * a[2][0] )
		     + a[0][2] * ( a[1][0] * a[2][1] - a[1][1] * a[2][0] );
	};

	std::vector<float> result( topZ.size(), std::numeric_limits<float>::quiet_NaN() );
	for ( int y = 0; y < rows; ++y )
	{
		for ( int x = 0; x < cols; ++x )
		{
			const size_t centre = static_cast<size_t>( y ) * cols + x;
			if ( isNaN( topZ[centre] ) )
			{
				continue;
			}
			const double z0   = topZ[centre];
			double       best = std::numeric_limits<double>::max();

			for ( const auto& win : windows )
			{
				double zu[9], zv[9], zz[9];
				int    k = 0;
				double n = 0, su = 0, sv = 0, suu = 0, svv = 0, suv = 0, sz = 0, suz = 0, svz = 0;
				for ( int dy = win[2]; dy <= win[3]; ++dy )
				{
					for ( int dx = win[0]; dx <= win[1]; ++dx )
					{
						const int nx = x + dx;
						const int ny = y + dy;
						if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows )
						{
							continue;
						}
						const float z = topZ[static_cast<size_t>( ny ) * cols + nx];
						if ( isNaN( z ) )
						{
							continue;
						}
						const double u = dx * cellSize;
						const double v = dy * cellSize;
						const double w = z - z0; // relative, for precision
						n += 1; su += u; sv += v; suu += u * u; svv += v * v; suv += u * v;
						sz += w; suz += u * w; svz += v * w;
						zu[k] = u; zv[k] = v; zz[k] = w; ++k;
					}
				}
				if ( k < 5 )
				{
					continue; // too few cells for a meaningful fit
				}
				// least squares plane z = a + b*u + c*v, by Cramer's rule
				const double m[3][3] = { { n, su, sv }, { su, suu, suv }, { sv, suv, svv } };
				const double r[3]    = { sz, suz, svz };
				const double d = det3( m );
				if ( std::fabs( d ) < 1e-12 )
				{
					continue; // cells in a line: no plane
				}
				double coef[3];
				for ( int c = 0; c < 3; ++c )
				{
					double mc[3][3];
					for ( int i = 0; i < 3; ++i )
					{
						for ( int j = 0; j < 3; ++j )
						{
							mc[i][j] = ( j == c ) ? r[i] : m[i][j];
						}
					}
					coef[c] = det3( mc ) / d;
				}
				double sum = 0.0;
				for ( int i = 0; i < k; ++i )
				{
					const double e = zz[i] - ( coef[0] + coef[1] * zu[i] + coef[2] * zv[i] );
					sum += e * e;
				}
				best = std::min( best, std::sqrt( sum / ( k - 3 ) ) ); // unbiased: 3 parameters fitted
			}
			if ( best < std::numeric_limits<double>::max() )
			{
				result[centre] = static_cast<float>( best );
			}
		}
	}
	return result;
}

std::vector<unsigned char> Classify( const std::vector<float>& topZ,
                                     const std::vector<float>& roughness,
                                     const std::vector<float>& greenness,
                                     double maxRoughness, double greenLimit,
                                     size_t& roughCells, size_t& greenCells )
{
	roughCells = 0;
	greenCells = 0;
	std::vector<unsigned char> mask( topZ.size(), 0 );
	const bool useGreen = ( greenness.size() == topZ.size() );
	for ( size_t i = 0; i < topZ.size(); ++i )
	{
		if ( isNaN( topZ[i] ) )
		{
			continue;
		}
		const float rough = roughness[i];
		if ( !isNaN( rough ) && rough > maxRoughness )
		{
			++roughCells;
			continue;
		}
		// green and not quite flat: tree canopy rather than a green roof
		if ( useGreen && !isNaN( greenness[i] ) && greenness[i] > greenLimit
		     && !isNaN( rough ) && rough > maxRoughness * 0.5 )
		{
			++greenCells;
			continue;
		}
		mask[i] = 1;
	}
	return mask;
}

std::vector<double> GroundBeside( const std::vector<int>& labels, const std::vector<float>& lowZ,
                                  int cols, int rows, int radius, int labelCount )
{
	// grow every building outwards together, each cell remembering the nearest building
	std::vector<int>           owner( labels.size(), 0 );
	std::vector<unsigned char> dist( labels.size(), 255 );
	std::vector<size_t>        frontier;
	for ( size_t i = 0; i < labels.size(); ++i )
	{
		if ( labels[i] != 0 )
		{
			owner[i] = labels[i];
			dist[i]  = 0;
			frontier.push_back( i );
		}
	}

	std::vector<std::vector<float>> samples( labelCount + 1 );
	for ( int step = 1; step <= radius && !frontier.empty(); ++step )
	{
		std::vector<size_t> next;
		for ( size_t i : frontier )
		{
			const int x = static_cast<int>( i % cols );
			const int y = static_cast<int>( i / cols );
			const int nx[4] = { x - 1, x + 1, x, x };
			const int ny[4] = { y, y, y - 1, y + 1 };
			for ( int k = 0; k < 4; ++k )
			{
				if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows )
				{
					continue;
				}
				const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
				if ( dist[j] != 255 )
				{
					continue;
				}
				dist[j]  = static_cast<unsigned char>( step );
				owner[j] = owner[i];
				next.push_back( j );
				if ( !isNaN( lowZ[j] ) && owner[j] > 0 && owner[j] <= labelCount )
				{
					samples[owner[j]].push_back( lowZ[j] );
				}
			}
		}
		frontier.swap( next );
	}

	std::vector<double> base( labelCount + 1, std::numeric_limits<double>::quiet_NaN() );
	for ( int label = 1; label <= labelCount; ++label )
	{
		std::vector<float>& s = samples[label];
		if ( s.empty() )
		{
			continue;
		}
		const size_t k = s.size() / 5; // 20th percentile: ground, not cars or hedges
		std::nth_element( s.begin(), s.begin() + static_cast<long>( k ), s.end() );
		base[label] = s[k];
	}
	return base;
}

namespace
{
	//! The traced cell steps as a smooth line through the middle of the cell sides: the edge
	//! as it was scanned, with the grid taken out
	Ring smoothOutline( const Ring& traced, double cs, double metre, int level )
	{
		static const int passesFor[4] = { 2, 6, 15, 35 };
		const double perMetre = std::max( 1.0, metre / cs );
		const int    rounds   = static_cast<int>( std::min( 800.0, passesFor[std::max( 0, std::min( 3, level ) )] * perMetre * perMetre ) );
		const double tracedArea = std::fabs( SignedArea( traced ) );
		const Ring   smoothed   = smoothRing( midpointRing( traced, cs ), rounds );
		for ( double t : { 0.5 * cs, 0.3 * cs, 0.1 * cs } )
		{
			Ring candidate = simplifyRing( smoothed, t );
			if ( candidate.size() >= 3 && std::fabs( SignedArea( candidate ) ) > 0.6 * tracedArea && !selfIntersects( candidate ) )
			{
				candidate = roundCorners( candidate, 1.5 * cs, 3 );
				return removeCollinear( candidate, cs * 0.01 );
			}
		}
		return removeCollinear( traced, cs * 0.01 );
	}

	//! Share of the outline's length on edges at 0, 45 or 90 degrees to theta
	double regularShare( const Ring& ring, double theta, double tolRad )
	{
		double total = 0.0, regular = 0.0;
		for ( size_t i = 0; i < ring.size(); ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % ring.size()];
			const double length = std::hypot( b.x - a.x, b.y - a.y );
			if ( length <= 0.0 ) continue;
			const double diff = std::remainder( std::atan2( b.y - a.y, b.x - a.x ) - theta, PI / 4.0 );
			total += length;
			if ( std::fabs( diff ) <= tolRad ) regular += length;
		}
		return ( total > 0.0 ) ? regular / total : 0.0;
	}
}

std::vector<Building> Extract( const std::vector<unsigned char>& occupancy,
                               const std::vector<float>&         topZ,
                               int cols, int rows, double originX, double originY,
                               const Params& params,
                               std::vector<int>& labels,
                               Stats& stats,
                               const std::vector<unsigned char>& seen,
                               const std::vector<float>& tallAbove )
{
	stats = Stats();
	std::vector<Building> buildings;
	labels.assign( occupancy.size(), 0 );
	if ( cols < 2 || rows < 2 || occupancy.size() != static_cast<size_t>( cols ) * rows )
	{
		return buildings;
	}

	const double cs        = params.cellSize;
	const double cellArea  = cs * cs;
	const size_t minCells  = static_cast<size_t>( std::ceil( params.minArea / cellArea ) );
	const size_t holeCells = static_cast<size_t>( std::ceil( params.holeArea / cellArea ) );

	// ---- 1. clean the mask ----
	std::vector<unsigned char> mask = occupancy;
	for ( unsigned char v : mask )
	{
		stats.occupied += v ? 1 : 0;
	}
	const bool   useSeen     = ( params.unseenFillArea > 0.0 && seen.size() == mask.size() );
	const size_t unseenCells = useSeen ? static_cast<size_t>( std::ceil( params.unseenFillArea / cellArea ) ) : 0;
	for ( int i = 0; i < params.closeCells; ++i ) dilate( mask, cols, rows );
	for ( int i = 0; i < params.closeCells; ++i ) erode( mask, cols, rows );
	std::vector<unsigned char> filledCells; // cells filled as the inside of a walls-only building
	std::vector<float>         fillHeight;  // and the height of the walls around them
	if ( useSeen )
	{
		// buildings seen only as walls: fill their unseen insides, so the opening below treats
		// them as solid buildings instead of thin wall lines. Leaks narrower than about a
		// metre into an unseen yard are cut first.
		const double metre  = ( params.unit > 0.0 ) ? params.unit : 1.0;
		const int    throat = std::max( 1, static_cast<int>( std::lround( metre / cs ) ) );
		stats.wallEnclosed += fillWalledInsides( mask, seen, topZ, cols, rows, std::max<size_t>( minCells, 1 ), unseenCells, throat, 0.75, filledCells, fillHeight,
		                                         tallAbove.size() == mask.size() ? tallAbove : std::vector<float>(), params.minWallHeight, params.fillYards );
		if ( stats.wallEnclosed > 0 )
		{
			// such a building's walls have gateways and open shop fronts up to a few metres wide:
			// close them. Only the filled inside and the walls within 3 m of it are grown, so a
			// fence or a cable running on from a corner is not thickened and nothing nearby is
			// pulled in.
			const int radius = std::max( params.closeCells, static_cast<int>( std::lround( 2.0 * metre / cs ) ) );
			const int reach  = static_cast<int>( std::lround( 3.0 * metre / cs ) );
			std::vector<unsigned char> walls( filledCells );
			std::vector<size_t>        frontier;
			for ( size_t i = 0; i < mask.size(); ++i )
			{
				if ( walls[i] ) frontier.push_back( i );
			}
			for ( int depth = 0; depth < reach && !frontier.empty(); ++depth )
			{
				std::vector<size_t> next;
				for ( size_t i : frontier )
				{
					const int x = static_cast<int>( i % cols );
					const int y = static_cast<int>( i / cols );
					const int nx[4] = { x - 1, x + 1, x, x };
					const int ny[4] = { y, y, y - 1, y + 1 };
					for ( int k = 0; k < 4; ++k )
					{
						if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
						const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
						if ( mask[j] && !walls[j] )
						{
							walls[j] = 1;
							next.push_back( j );
						}
					}
				}
				frontier.swap( next );
			}
			for ( int i = 0; i < radius; ++i ) dilate( walls, cols, rows );
			for ( int i = 0; i < radius; ++i ) erode( walls, cols, rows );
			for ( size_t i = 0; i < mask.size(); ++i )
			{
				if ( walls[i] ) mask[i] = 1;
			}
		}
	}
	size_t courtyards = 0;
	{
		const double metre = ( params.unit > 0.0 ) ? params.unit : 1.0;
		const int    halfWidth = useSeen ? std::max( 1, static_cast<int>( std::lround( 1.5 * metre / cs ) ) ) : 0; // courtyards are at least 3 m wide
		fillSmallHoles( mask, cols, rows, holeCells, courtyards, useSeen ? &seen : nullptr, unseenCells, &stats.wallEnclosed, halfWidth );
	}
	for ( int i = 0; i < params.openCells; ++i ) erode( mask, cols, rows );
	for ( int i = 0; i < params.openCells; ++i ) dilate( mask, cols, rows );
	for ( unsigned char v : mask )
	{
		stats.afterCleanup += v ? 1 : 0;
	}

	// ---- 2. separate buildings ----
	int count = 0;
	const bool split = params.splitByHeight && topZ.size() == mask.size();
	if ( split )
	{
		// cells added by the cleaning have no height yet: borrow the neighbours'
		std::vector<float>  height( mask.size(), std::numeric_limits<float>::quiet_NaN() );
		std::vector<size_t> frontier;
		for ( size_t i = 0; i < mask.size(); ++i )
		{
			if ( mask[i] && !isNaN( topZ[i] ) )
			{
				height[i] = topZ[i];
				frontier.push_back( i );
			}
		}
		while ( !frontier.empty() )
		{
			std::vector<size_t> next;
			for ( size_t i : frontier )
			{
				const int x = static_cast<int>( i % cols );
				const int y = static_cast<int>( i / cols );
				const int nx[4] = { x - 1, x + 1, x, x };
				const int ny[4] = { y, y, y - 1, y + 1 };
				for ( int k = 0; k < 4; ++k )
				{
					if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows )
					{
						continue;
					}
					const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
					if ( mask[j] && isNaN( height[j] ) )
					{
						height[j] = height[i];
						next.push_back( j );
					}
				}
			}
			frontier.swap( next );
		}
		// the filled inside of a walls-only building takes the height of its walls, so it stays
		// with its own walls and splits from a neighbour at another height
		if ( !filledCells.empty() )
		{
			for ( size_t i = 0; i < mask.size(); ++i )
			{
				if ( filledCells[i] ) height[i] = fillHeight[i];
			}
		}

		const float step = static_cast<float>( params.heightStep );
		count = labelParts( mask, cols, rows,
		                    [&]( size_t a, size_t b )
		                    {
			                    return isNaN( height[a] ) || isNaN( height[b] ) || std::fabs( height[a] - height[b] ) <= step;
		                    },
		                    labels );
		stats.segments = static_cast<size_t>( count );
		// thin parts (at most about 3 m thick) join the building they touch most
		const double metreUnits = ( params.unit > 0.0 ) ? params.unit : 1.0;
		const int thinCells = std::max( 1, static_cast<int>( std::lround( 1.5 * metreUnits / cs ) ) );
		const bool groundGrid = params.ground && params.ground->size() == mask.size();
		stats.merged   = mergeParts( labels, count, mask, cols, rows, minCells, thinCells, &height, 1.0 * metreUnits,
		                             groundGrid ? params.ground : nullptr, 2.5 * metreUnits );

		// ---- 2a. attached blocks at their own roof levels (Params::splitPeers): within each building its roof parts - cells
		// chained within 'fine' of each other, so a pitched or hipped roof stays one part; the small parts between them (the
		// cells along a step, holding both levels and the wall) go to the big part that reaches them first. Two touching big
		// parts are two buildings where their own levels (medians) stand peerStep or more apart and they are peers (see the
		// Params). The cell to cell chain above runs through the cells along a step and joins such blocks at any step ----
		if ( ( params.splitPeers || params.splitPorches ) && count > 0 && params.peerGround && params.peerGround->size() == mask.size() )
		{
			const std::vector<float>& groundOf = *params.peerGround;
			const float fine = static_cast<float>( std::max( 0.5 * metreUnits, 1.2 * cs ) );
			std::vector<int> sub;
			const int subCount = labelParts( mask, cols, rows, [&]( size_t a, size_t b )
			{
				return labels[a] == labels[b] && ( isNaN( height[a] ) || isNaN( height[b] ) || std::fabs( height[a] - height[b] ) <= fine );
			}, sub );
			std::vector<size_t> subCells( static_cast<size_t>( subCount ) + 1, 0 );
			for ( int s : sub ) if ( s > 0 ) ++subCells[static_cast<size_t>( s )];
			// each cell's big part: its own, or the first one to reach it through its building
			std::vector<int>    own( sub.size(), 0 );
			std::vector<size_t> frontier;
			for ( size_t i = 0; i < sub.size(); ++i )
				if ( sub[i] > 0 && subCells[static_cast<size_t>( sub[i] )] >= std::max<size_t>( minCells, 1 ) ) { own[i] = sub[i]; frontier.push_back( i ); }
			std::vector<std::vector<float>> levels( static_cast<size_t>( subCount ) + 1 ), above( static_cast<size_t>( subCount ) + 1 );
			for ( size_t i : frontier )
			{
				if ( isNaN( height[i] ) ) continue;
				levels[static_cast<size_t>( own[i] )].push_back( height[i] );
				if ( !isNaN( groundOf[i] ) ) above[static_cast<size_t>( own[i] )].push_back( height[i] - groundOf[i] );
			}
			while ( !frontier.empty() )
			{
				std::vector<size_t> next;
				for ( size_t i : frontier )
				{
					const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
					const int nx[4] = { x - 1, x + 1, x, x }, ny[4] = { y, y, y - 1, y + 1 };
					for ( int k = 0; k < 4; ++k )
					{
						if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
						const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
						if ( own[j] != 0 || labels[j] != labels[i] || labels[j] == 0 ) continue;
						own[j] = own[i];
						next.push_back( j );
					}
				}
				frontier.swap( next );
			}
			auto median = []( std::vector<float>& v ) -> float
			{
				if ( v.empty() ) return std::numeric_limits<float>::quiet_NaN();
				std::nth_element( v.begin(), v.begin() + static_cast<long>( v.size() / 2 ), v.end() );
				return v[v.size() / 2];
			};
			std::vector<float>  level( static_cast<size_t>( subCount ) + 1 ), stand( static_cast<size_t>( subCount ) + 1 );
			std::vector<float>  spreadOf( static_cast<size_t>( subCount ) + 1, std::numeric_limits<float>::quiet_NaN() ); // its middle half's heights
			std::vector<size_t> area( static_cast<size_t>( subCount ) + 1, 0 );
			for ( size_t s = 1; s <= static_cast<size_t>( subCount ); ++s )
			{
				std::vector<float>& v = levels[s];
				if ( v.size() >= 4 )
				{
					std::nth_element( v.begin(), v.begin() + static_cast<long>( v.size() / 4 ), v.end() );
					const float lo = v[v.size() / 4];
					std::nth_element( v.begin(), v.begin() + static_cast<long>( 3 * v.size() / 4 ), v.end() );
					spreadOf[s] = v[3 * v.size() / 4] - lo;
				}
				level[s] = median( v );
				stand[s] = median( above[s] );
			}
			for ( int o : own ) if ( o > 0 ) ++area[static_cast<size_t>( o )];
			// the borders between big parts of one building (and along how much of each the roof steps by a metre or more)
			std::map<std::pair<int, int>, size_t> border, stepped;
			std::vector<size_t> outside( static_cast<size_t>( subCount ) + 1, 0 ); // cell sides on the building's outside
			std::vector<size_t> bordering( static_cast<size_t>( subCount ) + 1, 0 ); // cell sides on another part
			for ( int y = 0; y < rows; ++y )
				for ( int x = 0; x < cols; ++x )
				{
					const size_t i = static_cast<size_t>( y ) * cols + x;
					if ( own[i] == 0 ) continue;
					outside[static_cast<size_t>( own[i] )] += ( x == 0 || !mask[i - 1] ) + ( x + 1 == cols || !mask[i + 1] ) + ( y == 0 || !mask[i - cols] )
					                                          + ( y + 1 == rows || !mask[i + cols] );
					for ( const size_t j : { x + 1 < cols ? i + 1 : i, y + 1 < rows ? i + cols : i } )
						if ( j != i && own[j] != 0 && own[j] != own[i] && labels[j] == labels[i] )
						{
							const std::pair<int, int> key{ std::min( own[i], own[j] ), std::max( own[i], own[j] ) };
							++border[key];
							++bordering[static_cast<size_t>( own[i] )];
							++bordering[static_cast<size_t>( own[j] )];
							if ( !isNaN( height[i] ) && !isNaN( height[j] ) && std::fabs( height[i] - height[j] ) >= 1.0 * metreUnits ) ++stepped[key];
						}
				}
			// a porch's roof (Params::splitPorches; the shared way, PostTerra's note 12.2): a flat part 1.5 m or more under
			// the part it adjoins, 25 m2 or more and 1.5 m wide or more, mostly outside that part's convex hull, the roof
			// stepping by a metre or more along half their border or more - a plate on its columns before the house (the
			// shared test scan's porch house: a 3 m roof on four columns, one building with the house before)
			auto hullOf = [&]( int part ) -> std::vector<std::pair<double, double>>
			{
				std::vector<std::pair<double, double>> p;
				for ( size_t i = 0; i < own.size(); ++i )
					if ( own[i] == part ) p.emplace_back( static_cast<double>( i % cols ), static_cast<double>( i / cols ) );
				std::sort( p.begin(), p.end() );
				p.erase( std::unique( p.begin(), p.end() ), p.end() );
				if ( p.size() < 3 ) return p;
				auto cross = []( const std::pair<double, double>& o, const std::pair<double, double>& a, const std::pair<double, double>& b )
				{ return ( a.first - o.first ) * ( b.second - o.second ) - ( a.second - o.second ) * ( b.first - o.first ); };
				std::vector<std::pair<double, double>> h( 2 * p.size() );
				size_t k = 0;
				for ( size_t i = 0; i < p.size(); ++i ) { while ( k >= 2 && cross( h[k - 2], h[k - 1], p[i] ) <= 0.0 ) --k; h[k++] = p[i]; }
				for ( size_t i = p.size() - 1, t = k + 1; i-- > 0; ) { while ( k >= t && cross( h[k - 2], h[k - 1], p[i] ) <= 0.0 ) --k; h[k++] = p[i]; }
				h.resize( k - 1 );
				return h; // counter-clockwise
			};
			auto porchOf = [&]( size_t low, size_t high ) -> bool
			{
				if ( !params.splitPorches || isNaN( level[low] ) || isNaN( level[high] ) || isNaN( spreadOf[low] ) ) return false;
				if ( level[high] - level[low] < 1.5 * metreUnits || area[high] < area[low] || spreadOf[low] > 0.3 * metreUnits ) return false;
				const double cellM2 = ( cs / metreUnits ) * ( cs / metreUnits );
				if ( area[low] * cellM2 < 25.0 ) return false;
				const double perimeterM = ( outside[low] + bordering[low] ) * cs / metreUnits;
				if ( perimeterM <= 0.0 || 2.0 * area[low] * cellM2 / perimeterM < 1.5 ) return false;
				const std::pair<int, int> key{ static_cast<int>( std::min( low, high ) ), static_cast<int>( std::max( low, high ) ) };
				const auto st = stepped.find( key );
				if ( st == stepped.end() || 2 * st->second < border[key] ) return false;
				const std::vector<std::pair<double, double>> hull = hullOf( static_cast<int>( high ) );
				if ( hull.size() < 3 ) return false;
				size_t out = 0;
				for ( size_t i = 0; i < own.size(); ++i )
				{
					if ( own[i] != static_cast<int>( low ) ) continue;
					const double px = static_cast<double>( i % cols ), py = static_cast<double>( i / cols );
					bool inside = true;
					for ( size_t e = 0; e < hull.size() && inside; ++e )
					{
						const auto& A = hull[e];
						const auto& B = hull[( e + 1 ) % hull.size()];
						inside = ( B.first - A.first ) * ( py - A.second ) - ( B.second - A.second ) * ( px - A.first ) >= -0.5;
					}
					if ( !inside ) ++out;
				}
				if ( 2 * out < area[low] ) return false;
				// the shared guard (both apps, 18 Nov 2026: the rule alone split annexes with walls off four of Leica's 22
				// clips, and PostTerra's long walkway canopies and eave strips): 20 m long at most and 2.3 m wide or more; its
				// outer edge open underneath along 60 % or more (nothing from 1 m over the ground to under the roof); and two
				// columns or more under it - small groups of cells with something under the roof, 1.6 m across at most
				{
					double sx = 0.0, sy = 0.0, n = 0.0;
					for ( size_t i = 0; i < own.size(); ++i )
						if ( own[i] == static_cast<int>( low ) ) { sx += static_cast<double>( i % cols ); sy += static_cast<double>( i / cols ); n += 1.0; }
					if ( n < 3.0 ) return false;
					const double mx = sx / n, my = sy / n;
					double cxx = 0.0, cyy = 0.0, cxy = 0.0;
					for ( size_t i = 0; i < own.size(); ++i )
						if ( own[i] == static_cast<int>( low ) )
						{
							const double dx = static_cast<double>( i % cols ) - mx, dy = static_cast<double>( i / cols ) - my;
							cxx += dx * dx; cyy += dy * dy; cxy += dx * dy;
						}
					const double angle = 0.5 * std::atan2( 2.0 * cxy, cxx - cyy ), ux = std::cos( angle ), uy = std::sin( angle );
					double lo = 1e30, hi = -1e30;
					for ( size_t i = 0; i < own.size(); ++i )
						if ( own[i] == static_cast<int>( low ) )
						{
							const double t = ( static_cast<double>( i % cols ) - mx ) * ux + ( static_cast<double>( i / cols ) - my ) * uy;
							lo = std::min( lo, t ); hi = std::max( hi, t );
						}
					const double lengthM = ( hi - lo + 1.0 ) * cs / metreUnits;
					const double widthM  = area[low] * cellM2 / std::max( 1e-9, lengthM );
					if ( lengthM > 20.0 || widthM < 2.3 ) return false;
				}
				if ( !params.underRoof || params.underRoof->size() != own.size() ) return false;
				const std::vector<unsigned char>& under = *params.underRoof;
				size_t rimCells = 0, openRim = 0;
				for ( size_t i = 0; i < own.size(); ++i )
				{
					if ( own[i] != static_cast<int>( low ) ) continue;
					const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
					const bool rim = x == 0 || y == 0 || x + 1 == cols || y + 1 == rows || !mask[i - 1] || !mask[i + 1] || !mask[i - cols] || !mask[i + cols];
					if ( !rim ) continue;
					++rimCells;
					openRim += under[i] ? 0 : 1;
				}
				if ( rimCells == 0 || openRim * 10 < rimCells * 6 ) return false;
				std::vector<int> group;
				const int groups = labelParts( under, cols, rows, [&]( size_t a, size_t b ) { return own[a] == static_cast<int>( low ) && own[b] == static_cast<int>( low ); },
				                               group );
				std::vector<int> gx0( static_cast<size_t>( groups ) + 1, cols ), gx1( static_cast<size_t>( groups ) + 1, -1 ), gy0( gx0 ), gy1( gx1 );
				std::vector<char> inPart( static_cast<size_t>( groups ) + 1, 0 );
				for ( size_t i = 0; i < group.size(); ++i )
				{
					const int g = group[i];
					if ( g <= 0 || own[i] != static_cast<int>( low ) ) continue;
					inPart[static_cast<size_t>( g )] = 1;
					const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
					gx0[static_cast<size_t>( g )] = std::min( gx0[static_cast<size_t>( g )], x ); gx1[static_cast<size_t>( g )] = std::max( gx1[static_cast<size_t>( g )], x );
					gy0[static_cast<size_t>( g )] = std::min( gy0[static_cast<size_t>( g )], y ); gy1[static_cast<size_t>( g )] = std::max( gy1[static_cast<size_t>( g )], y );
				}
				int columns = 0;
				const int maxCells = std::max( 1, static_cast<int>( std::ceil( 1.6 * metreUnits / cs ) ) );
				for ( int g = 1; g <= groups; ++g )
					if ( inPart[static_cast<size_t>( g )] && gx1[static_cast<size_t>( g )] - gx0[static_cast<size_t>( g )] < maxCells
					     && gy1[static_cast<size_t>( g )] - gy0[static_cast<size_t>( g )] < maxCells )
						++columns;
				return columns >= 2;
			};
			std::vector<int> parent( static_cast<size_t>( subCount ) + 1 );
			std::iota( parent.begin(), parent.end(), 0 );
			const double step    = params.peerStep * metreUnits;
			const size_t minWall = static_cast<size_t>( std::ceil( 3.0 * metreUnits / cs ) ); // a step along 3 m or more, not a corner
			std::set<std::pair<int, int>> porchPairs;
			for ( const auto& b : border )
			{
				const size_t a = static_cast<size_t>( b.first.first ), c = static_cast<size_t>( b.first.second );
				bool apart = params.splitPeers && b.second >= minWall && !isNaN( level[a] ) && !isNaN( level[c] ) && std::fabs( level[a] - level[c] ) >= step;
				if ( apart )
				{
					const float lo = std::min( stand[a], stand[c] ), hi = std::max( stand[a], stand[c] );
					apart = !isNaN( lo ) && !isNaN( hi ) && hi > 0.0f && lo >= 0.75f * hi
					        && std::min( area[a], area[c] ) * 2 >= std::max( area[a], area[c] )
					        // each a block on the building's outside, not a raised part within it (Pejabat Jabatan Muzium: an
					        // inner roof split off, then taken for trees, left a courtyard): its outside edge at least as long
					        // as the step between them
					        && outside[a] >= b.second && outside[c] >= b.second;
				}
				const bool porch = !apart && b.second >= minWall && ( porchOf( a, c ) || porchOf( c, a ) );
				if ( porch ) { ++stats.porchesSplit; porchPairs.insert( b.first ); }
				if ( !apart && !porch ) parent[static_cast<size_t>( findRoot( parent, static_cast<int>( a ) ) )] = findRoot( parent, static_cast<int>( c ) );
			}
			// a building whose big parts stay in more than one group: each further group a building of its own
			std::map<int, std::map<int, int>> groupLabel; // building -> group root -> new label
			size_t newGroups = 0;
			for ( size_t i = 0; i < own.size(); ++i )
			{
				if ( own[i] == 0 ) continue;
				const int root = findRoot( parent, own[i] );
				std::map<int, int>& groups = groupLabel[labels[i]];
				if ( groups.find( root ) == groups.end() )
				{
					const bool first = groups.empty();
					groups[root] = first ? labels[i] : ++count;
					if ( !first ) ++newGroups;
				}
			}
			stats.peersSplit = newGroups > stats.porchesSplit ? newGroups - stats.porchesSplit : 0; // (the rest are porches)
			// (the blocks split apart and their levels, for the edge fitting after: the higher one's edge is fitted to its own
			// roof, not to the lower roof's points beside it)
			std::vector<int> buildingOf( static_cast<size_t>( subCount ) + 1, 0 );
			for ( size_t i = 0; i < own.size(); ++i )
				if ( own[i] != 0 ) buildingOf[static_cast<size_t>( own[i] )] = labels[i];
			for ( const auto& b : border )
			{
				const int a = b.first.first, c = b.first.second;
				const int la = groupLabel[buildingOf[static_cast<size_t>( a )]][findRoot( parent, a )];
				const int lc = groupLabel[buildingOf[static_cast<size_t>( c )]][findRoot( parent, c )];
				if ( la == lc ) continue;
				const bool aLow = level[static_cast<size_t>( a )] < level[static_cast<size_t>( c )];
				Stats::PeerStep s;
				s.lower      = aLow ? la : lc;
				s.upper      = aLow ? lc : la;
				s.lowerLevel = std::min( level[static_cast<size_t>( a )], level[static_cast<size_t>( c )] );
				s.upperLevel = std::max( level[static_cast<size_t>( a )], level[static_cast<size_t>( c )] );
				s.porch      = porchPairs.count( b.first ) > 0;
				stats.peerSteps.push_back( s );
			}
			for ( size_t i = 0; i < own.size(); ++i )
				if ( own[i] != 0 ) labels[i] = groupLabel[labels[i]][findRoot( parent, own[i] )];
		}
	}
	else
	{
		count = labelParts( mask, cols, rows, []( size_t, size_t ) { return true; }, labels );
		stats.segments = static_cast<size_t>( count );
	}

	// ---- 2b. buildings joined by a narrow link (a covered walkway 2 m wide between two blocks) are two buildings ----
	// each building's cells taken in by 1.5 m: a link under 3 m wide goes. Where that leaves two cores or more of 100 m2
	// or more, and the cores grown back by 1.5 m are 90 % of the building or more (blocks and a thin link, not a ragged
	// roof full of gaps), every cell goes to the core nearest it along the building, and each core is a building of its own
	// (the two halves of the link are stubs, which squaring drops as bumps). kch_cbd_1: two blocks 80 m long, joined by a
	// walkway, came out as one outline wrapped round both. (Cores of 25 m2 and no 90 % cut Sample-Layout's ragged
	// 1,186 m2 block in two, and parts of what had been left out as trees came back as buildings: 0.877 -> 0.555)
	if ( params.splitNecks && count > 0 )
	{
		const double unitM = ( params.unit > 0.0 ) ? params.unit : 1.0;
		const int    reach = std::max( 1, static_cast<int>( std::lround( 1.5 * unitM / cs ) ) );
		const size_t coreMin = static_cast<size_t>( std::ceil( 100.0 * unitM * unitM / cellArea ) );
		// how far each cell is inside its building (in cells, square steps): 1 on the edge
		std::vector<int>    depth( labels.size(), 0 );
		std::vector<size_t> frontier;
		for ( int y = 0; y < rows; ++y )
		{
			for ( int x = 0; x < cols; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * cols + x;
				if ( labels[i] == 0 ) continue;
				bool edge = x == 0 || y == 0 || x + 1 == cols || y + 1 == rows;
				for ( int dy = -1; dy <= 1 && !edge; ++dy )
					for ( int dx = -1; dx <= 1 && !edge; ++dx )
						edge = labels[static_cast<size_t>( y + dy ) * cols + x + dx] != labels[i];
				if ( edge )
				{
					depth[i] = 1;
					frontier.push_back( i );
				}
			}
		}
		for ( int d = 1; d < reach && !frontier.empty(); ++d )
		{
			std::vector<size_t> next;
			for ( size_t i : frontier )
			{
				const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int nx = x + dx, ny = y + dy;
						if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
						const size_t j = static_cast<size_t>( ny ) * cols + nx;
						if ( labels[j] != labels[i] || depth[j] != 0 ) continue;
						depth[j] = d + 1;
						next.push_back( j );
					}
			}
			frontier.swap( next );
		}
		std::vector<unsigned char> core( labels.size(), 0 );
		for ( size_t i = 0; i < labels.size(); ++i ) core[i] = ( labels[i] != 0 && depth[i] == 0 ) ? 1 : 0; // deeper than 'reach'
		std::vector<int> cores;
		const int coreCount = labelParts( core, cols, rows, [&]( size_t a, size_t b ) { return labels[a] == labels[b]; }, cores );
		std::vector<size_t> coreSize( static_cast<size_t>( coreCount ) + 1, 0 );
		std::vector<int>    coreOf( static_cast<size_t>( coreCount ) + 1, 0 ); // the building each core is in
		for ( size_t i = 0; i < cores.size(); ++i )
			if ( cores[i] )
			{
				++coreSize[static_cast<size_t>( cores[i] )];
				coreOf[static_cast<size_t>( cores[i] )] = labels[i];
			}
		std::vector<int> bigCores( static_cast<size_t>( count ) + 1, 0 );
		for ( int c = 1; c <= coreCount; ++c )
			if ( coreSize[static_cast<size_t>( c )] >= coreMin ) ++bigCores[static_cast<size_t>( coreOf[static_cast<size_t>( c )] )];
		// ... and their big cores grown back by 'reach' within it make 90 % of it or more
		{
			std::vector<size_t> labelCells( static_cast<size_t>( count ) + 1, 0 ), regrown( static_cast<size_t>( count ) + 1, 0 );
			std::vector<unsigned char> grown( labels.size(), 0 );
			frontier.clear();
			for ( size_t i = 0; i < labels.size(); ++i )
			{
				if ( labels[i] == 0 ) continue;
				++labelCells[static_cast<size_t>( labels[i] )];
				if ( bigCores[static_cast<size_t>( labels[i] )] >= 2 && cores[i] && coreSize[static_cast<size_t>( cores[i] )] >= coreMin )
				{
					grown[i] = 1;
					++regrown[static_cast<size_t>( labels[i] )];
					frontier.push_back( i );
				}
			}
			for ( int d = 0; d < reach && !frontier.empty(); ++d )
			{
				std::vector<size_t> next;
				for ( size_t i : frontier )
				{
					const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
					for ( int dy = -1; dy <= 1; ++dy )
						for ( int dx = -1; dx <= 1; ++dx )
						{
							const int nx = x + dx, ny = y + dy;
							if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
							const size_t j = static_cast<size_t>( ny ) * cols + nx;
							if ( grown[j] || labels[j] != labels[i] ) continue;
							grown[j] = 1;
							++regrown[static_cast<size_t>( labels[j] )];
							next.push_back( j );
						}
				}
				frontier.swap( next );
			}
			for ( int l = 1; l <= count; ++l )
				if ( bigCores[static_cast<size_t>( l )] >= 2 && regrown[static_cast<size_t>( l )] < 0.9 * labelCells[static_cast<size_t>( l )] ) bigCores[static_cast<size_t>( l )] = 0;
		}
		// each big core of a building with two or more: a building number (the first keeps the building's own)
		std::vector<int> newLabel( static_cast<size_t>( coreCount ) + 1, 0 );
		std::vector<unsigned char> firstTaken( static_cast<size_t>( count ) + 1, 0 );
		int added = 0;
		for ( int c = 1; c <= coreCount; ++c )
		{
			const int l = coreOf[static_cast<size_t>( c )];
			if ( coreSize[static_cast<size_t>( c )] < coreMin || bigCores[static_cast<size_t>( l )] < 2 ) continue;
			if ( !firstTaken[static_cast<size_t>( l )] )
			{
				firstTaken[static_cast<size_t>( l )] = 1;
				newLabel[static_cast<size_t>( c )] = l;
			}
			else
			{
				newLabel[static_cast<size_t>( c )] = count + ( ++added );
			}
		}
		if ( added > 0 )
		{
			// every cell of a split building to the nearest big core, along the building
			std::vector<int> assigned( labels.size(), 0 );
			frontier.clear();
			for ( size_t i = 0; i < cores.size(); ++i )
				if ( cores[i] && newLabel[static_cast<size_t>( cores[i] )] )
				{
					assigned[i] = newLabel[static_cast<size_t>( cores[i] )];
					frontier.push_back( i );
				}
			while ( !frontier.empty() )
			{
				std::vector<size_t> next;
				for ( size_t i : frontier )
				{
					const int x = static_cast<int>( i % cols ), y = static_cast<int>( i / cols );
					const int nx[4] = { x - 1, x + 1, x, x };
					const int ny[4] = { y, y, y - 1, y + 1 };
					for ( int k = 0; k < 4; ++k )
					{
						if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
						const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
						if ( assigned[j] || labels[j] != labels[i] ) continue;
						assigned[j] = assigned[i];
						next.push_back( j );
					}
				}
				frontier.swap( next );
			}
			for ( size_t i = 0; i < labels.size(); ++i )
				if ( assigned[i] ) labels[i] = assigned[i];
			count += added;
			stats.necksSplit += static_cast<size_t>( added );
		}
	}

	// ---- 3. drop small parts, renumber the rest 1..n ----
	std::vector<size_t> cells( count + 1, 0 );
	for ( int v : labels )
	{
		if ( v != 0 ) ++cells[v];
	}
	std::vector<int> renumber( count + 1, 0 );
	int kept = 0;
	for ( int a = 1; a <= count; ++a )
	{
		if ( cells[a] >= minCells )
		{
			renumber[a] = ++kept;
		}
		else
		{
			++stats.tooSmall;
		}
	}
	for ( int& v : labels )
	{
		v = ( v != 0 ) ? renumber[v] : 0;
	}
	{
		std::vector<Stats::PeerStep> steps;
		for ( Stats::PeerStep s : stats.peerSteps )
		{
			if ( s.lower <= 0 || s.upper <= 0 || s.lower > count || s.upper > count ) continue;
			s.lower = renumber[static_cast<size_t>( s.lower )];
			s.upper = renumber[static_cast<size_t>( s.upper )];
			if ( s.lower > 0 && s.upper > 0 ) steps.push_back( s );
		}
		stats.peerSteps.swap( steps );
	}

	// bounding box of each building, to trace it in a small window
	std::vector<int> bx0( kept + 1, cols ), by0( kept + 1, rows ), bx1( kept + 1, -1 ), by1( kept + 1, -1 );
	std::vector<size_t> keptCells( kept + 1, 0 ), filledOf( kept + 1, 0 );
	for ( int y = 0; y < rows; ++y )
	{
		for ( int x = 0; x < cols; ++x )
		{
			const size_t i = static_cast<size_t>( y ) * cols + x;
			const int    v = labels[i];
			if ( v == 0 ) continue;
			bx0[v] = std::min( bx0[v], x ); bx1[v] = std::max( bx1[v], x );
			by0[v] = std::min( by0[v], y ); by1[v] = std::max( by1[v], y );
			++keptCells[v];
			if ( !filledCells.empty() && filledCells[i] ) ++filledOf[v];
		}
	}

	// ---- 4. trace, simplify, square ----
	const double metre   = ( params.unit > 0.0 ) ? params.unit : 1.0;
	// never finer than these distances in metres, whatever the grid: a 0.25 m grid on a dense
	// scan must not keep 1-2 m zigzags as if they were real corners
	const double tol     = ( params.simplify > 0.0 ) ? params.simplify : std::max( 1.5 * cs, 0.6 * metre );
	const double tolRad  = params.squareTolDeg * PI / 180.0;
	const double minJog  = std::max( 3.0 * cs, 2.0 * metre ); // steps in a wall shorter than this are jogs, not corners
	// off-axis pieces are staircase left-overs: try dropping longer ones first,
	// then shorter ones if that pulls the outline too far from what was traced
	const double slants[2] = { std::max( 6.0 * cs, 2.5 * metre ), minJog };
	// right angles: every edge snapped to one of the two main directions (all corners 90 degrees);
	// if that is not faithful, the gentler squaring (only edges close to the main directions)
	const double strictRad = PI / 4.0 - 1e-6;
	auto square = [&]( Ring& ring, double theta )
	{
		for ( double t : { params.rightAngles ? strictRad : tolRad, tolRad } )
		{
			for ( double slant : slants )
			{
				if ( squareRing( ring, theta, t, std::max( 0.75 * metre, std::min( 2.0 * cs + tol, 1.25 * metre ) ), minJog, slant ) )
				{
					return true;
				}
			}
		}
		return false;
	};
	// right angles, last resort: a rectangle with the outline's orientation, its sides placed
	// past 95% of the boundary points (so a few ragged bits do not push them out) and then
	// scaled to the traced area. Only when the outline fills its rectangle well.
	auto rectangleFallback = [&]( const Ring& traced, Ring& ring ) -> bool
	{
		Ring   rectangle;
		double length = 0.0, width = 0.0;
		const double rectArea   = minimumRectangle( traced, rectangle, length, width );
		const double tracedArea = std::fabs( SignedArea( traced ) );
		if ( rectArea <= 0.0 || tracedArea < 0.8 * rectArea )
		{
			return false;
		}
		// orientation of the rectangle's long side
		const double ux0 = rectangle[1].x - rectangle[0].x, uy0 = rectangle[1].y - rectangle[0].y;
		const double len = std::hypot( ux0, uy0 );
		if ( len <= 0.0 )
		{
			return false;
		}
		const double ux = ux0 / len, uy = uy0 / len;
		std::vector<double> us, vs;
		for ( const Point& p : midpointRing( traced, cs ) )
		{
			us.push_back( p.x * ux + p.y * uy );
			vs.push_back( -p.x * uy + p.y * ux );
		}
		std::sort( us.begin(), us.end() );
		std::sort( vs.begin(), vs.end() );
		const size_t lo = static_cast<size_t>( 0.05 * ( us.size() - 1 ) );
		const size_t hi = static_cast<size_t>( 0.95 * ( us.size() - 1 ) );
		double u0 = us[lo], u1 = us[hi], v0 = vs[lo], v1 = vs[hi];
		const double area = ( u1 - u0 ) * ( v1 - v0 );
		if ( area <= 0.0 )
		{
			return false;
		}
		// same area as the traced outline, same centre
		const double k  = std::sqrt( tracedArea / area );
		const double cu = ( u0 + u1 ) / 2.0, cv = ( v0 + v1 ) / 2.0;
		u0 = cu + ( u0 - cu ) * k; u1 = cu + ( u1 - cu ) * k;
		v0 = cv + ( v0 - cv ) * k; v1 = cv + ( v1 - cv ) * k;
		auto at = [&]( double u, double v ) { return Point{ u * ux - v * uy, u * uy + v * ux }; };
		ring = { at( u0, v0 ), at( u1, v0 ), at( u1, v1 ), at( u0, v1 ) };
		if ( SignedArea( ring ) < 0.0 )
		{
			std::reverse( ring.begin(), ring.end() );
		}
		return true;
	};
	size_t lastSimplified = 0; // corners after Douglas-Peucker, for the report
	// perimeter^2 / (4 pi area): 1 for a circle, 1.27 for a square. Trees and bushes come out
	// round; a building is never rounder than a square.
	auto compactness = []( const Ring& ring )
	{
		const double area = std::fabs( SignedArea( ring ) );
		const double perimeter = ringLength( ring );
		return ( area > 0.0 ) ? perimeter * perimeter / ( 4.0 * PI * area ) : 0.0;
	};
	double lastRoundness = 0.0;
	// edges 1-3: turn the traced cell steps into straight lines, curves, or leave them
	const double straightTol = ( params.simplify > 0.0 ) ? params.simplify : std::max( 0.8 * cs, 0.5 * metre );
	auto shape = [&]( const Ring& traced, bool isOuter, double& theta, bool& squared ) -> Ring
	{
		squared = false;
		if ( params.edges == 3 )
		{
			return removeCollinear( traced, cs * 0.01 );
		}
		const double tracedArea = std::fabs( SignedArea( traced ) );
		const Ring   middle     = midpointRing( traced, cs );

		// iron out the ragged edges (sparse points at the edge of a roof, wall or tree),
		// less and less if it would change the shape too much
		static const int passesFor[4] = { 0, 6, 15, 35 };
		const int level = std::max( 0, std::min( 3, params.smoothing ) );
		Ring result;
		for ( int l = level; l >= 0 && result.empty(); --l )
		{
			// the same smoothing in metres on any grid: finer cells need more rounds
			const double perMetre = std::max( 1.0, metre / cs );
			const int    rounds   = static_cast<int>( std::min( 800.0, passesFor[l] * perMetre * perMetre ) );
			const Ring smoothed = smoothRing( middle, rounds );
			const double base   = ( params.edges == 0 ) ? tol : ( params.edges == 2 ? 0.5 * cs : straightTol );
			for ( double t : { base, 0.5 * cs, 0.3 * cs } )
			{
				Ring candidate = simplifyRing( smoothed, t );
				const double area = std::fabs( SignedArea( candidate ) );
				if ( candidate.size() >= 3 && area > 0.6 * tracedArea && !selfIntersects( candidate ) )
				{
					result = candidate;
					break;
				}
			}
		}
		if ( result.empty() )
		{
			return removeCollinear( traced, cs * 0.01 ); // too thin to straighten safely
		}

		if ( isOuter )
		{
			theta = mainDirection( result );

			// long thin shapes (walls, fences, hedge rows) become one straight rectangle
			if ( params.square )
			{
				Ring   rectangle;
				double length = 0.0, width = 0.0;
				const double rectArea = minimumRectangle( traced, rectangle, length, width );
				const double elongation = ( width > 0.0 ) ? length / width : 0.0;
				if ( rectArea > 0.0 && ( ( elongation >= 5.0 && tracedArea >= 0.6 * rectArea )
				                         || ( elongation >= 8.0 && tracedArea >= 0.45 * rectArea ) ) )
				{
					squared = true;
					return rectangle;
				}
			}
		}
		lastSimplified = result.size();
		lastRoundness  = compactness( result );
		// square corners where the shape is square (buildings, walls)
		if ( params.square && ( params.edges == 0 || rectilinearShare( result, theta, tolRad ) >= params.squareShare ) )
		{
			squared = square( result, theta );
			if ( !squared && params.rightAngles && isOuter )
			{
				squared = rectangleFallback( traced, result );
			}
			result  = removeCollinear( result, cs * 0.05 );
		}
		// smooth: everything else gets rounded corners (trees, bushes)
		if ( params.edges == 2 && !squared )
		{
			result = roundCorners( result, 1.5 * cs, 3 );
			result = removeCollinear( result, cs * 0.01 );
		}
		return result;
	};

	for ( int label = 1; label <= kept; ++label )
	{
		std::vector<Ring> rings = traceLabel( labels, cols, rows, label, bx0[label], by0[label], bx1[label], by1[label],
		                                      originX, originY, cs );
		if ( rings.empty() )
		{
			continue;
		}

		Building b;
		b.label = label;
		b.cells = keptCells[label];

		// the outline is the counter-clockwise ring with the largest area
		size_t outerIndex = rings.size();
		double outerArea  = 0.0;
		for ( size_t i = 0; i < rings.size(); ++i )
		{
			const double a = SignedArea( rings[i] );
			if ( a > outerArea )
			{
				outerArea  = a;
				outerIndex = i;
			}
		}
		if ( outerIndex == rings.size() )
		{
			continue;
		}

		double theta = 0.0;
		Ring   outer;
		if ( params.edges == 0 && params.smoothing == 0 )
		{
			outer = simplifyRing( rings[outerIndex], tol );
			theta = mainDirection( outer );
			lastSimplified = outer.size();
			lastRoundness  = compactness( outer );
			if ( params.square )
			{
				b.squared = square( outer, theta );
				if ( !b.squared && params.rightAngles )
				{
					b.squared = rectangleFallback( rings[outerIndex], outer );
				}
				outer     = removeCollinear( outer, cs * 0.05 );
			}
		}
		else
		{
			lastSimplified = 0;
			lastRoundness  = 0.0;
			outer = shape( rings[outerIndex], true, theta, b.squared );
		}
		// buildings: when the result still has slanted corners, the best-fitting rectangle if it fits
		b.rightAngled = allRightAngles( outer, 3.0 );
		// a tree or a bush is round, however ragged its edge: its outline measures under 1.15, or
		// its convex hull (the ragged edge taken out) under 1.08. A square measures 1.27; a
		// building with cut-off corners comes down to about 1.2 (outline) and 1.1 (hull).
		const double hullRoundness = compactness( convexHull( rings[outerIndex] ) );
		const bool roundish = ( lastRoundness > 0.0 && lastRoundness < 1.15 ) || ( hullRoundness > 0.0 && hullRoundness < 1.08 );
		std::vector<Ring> regular; // the regularised rings (outer first), when they were made
		b.smooth = smoothOutline( rings[outerIndex], cs, metre, std::max( 1, params.smoothing ) );
		b.traced = midpointRing( rings[outerIndex], cs );
		// the building's own outline: the traced edge in straight runs (what squaring is checked against, and kept when it fails)
		const Ring ownRing = simplifyRing( b.smooth.size() >= 3 ? b.smooth : rings[outerIndex], straightTol );
		if ( roundish && params.rightAngles && params.edges == 0 )
		{
			b.rightAngled = false;
			b.squared     = false;
		}
		else if ( params.rightAngles && params.square )
		{
			// the building's cells on a metre grid turned to its main direction: bumps go, every
			// corner is square (or a 45 degree chamfer), whatever the traced outline looked like
			const double rawArea = std::fabs( SignedArea( rings[outerIndex] ) );
			// two ways (the metre grid as it falls, and slid onto the building's edges with each cell counted by area - see
			// regularize): the one that passes and keeps closer to the traced edge. Slid, the test buildings of 0.4 m cells
			// lost their stubs and tabs; as it falls, Sample-Layout's ragged 1,186 m2 block keeps its squared corners (slid,
			// it came out 13 % small). Slid only to better a building squared as it falls: which shapes are squared (and so
			// buildings, not trees) stays as it was - slid alone, Madison's sparse scan gained five doubtful buildings
			double closest = std::numeric_limits<double>::max();
			for ( bool aligned : { false, true } )
			{
				if ( aligned && regular.empty() ) break;
				std::vector<Ring> candidate = regularize( labels, cols, label, bx0[label], by0[label], bx1[label], by1[label],
				                                          originX, originY, cs, theta, std::max( metre, cs ), metre, params.holeArea, aligned );
				if ( candidate.empty() ) continue;
				const double area = std::fabs( SignedArea( candidate.front() ) );
				const double tolerance = squaringTolerance( rawArea, metre );
				if ( std::fabs( area - rawArea ) > tolerance * rawArea || selfIntersects( candidate.front() )
				     || shapeChanged( rings[outerIndex], candidate.front(), ownRing, cs, tolerance, metre, theta ) )
				{
					continue;
				}
				const double off = ringMismatch( rings[outerIndex], candidate.front(), cs );
				if ( off < closest )
				{
					closest = off;
					regular.swap( candidate );
				}
			}
			// a building: nearly all of the regular outline runs square to its main direction (or
			// on a 45 degree chamfer), and it is not a maze of jogs
			const bool regularIsBuilding = !regular.empty()
			                               && regularShare( regular.front(), theta, 3.0 * PI / 180.0 ) >= 0.85
			                               && regular.front().size() <= 40;
			if ( params.edges == 0 )
			{
				if ( !regular.empty() )
				{
					outer         = regular.front();
					b.squared     = true;
					b.rightAngled = regularIsBuilding;
				}
				else if ( !b.rightAngled )
				{
					Ring rectangle;
					if ( rectangleFallback( rings[outerIndex], rectangle ) )
					{
						outer         = rectangle;
						b.squared     = true;
						b.rightAngled = true;
					}
				}
			}
			else
			{
				// the styled line stays the outline; the regular one comes alongside when it is a building
				if ( !regularIsBuilding )
				{
					regular.clear();
				}
			}
			if ( !regular.empty() )
			{
				b.regular = regular.front();
			}
		}
		// a squared outline that changed the building's area by more than its size allows lost (or added) a part of it -
		// the IGN tile's 4,400 m2 complex, its wings at two angles, was squared to one direction and lost a 1,200 m2 wing:
		// its own shape instead (the traced edge in straight runs), every wing kept
		if ( b.squared && params.edges == 0 )
		{
			// (or changed its shape that much: the star squared into an octagon, its area within 2.5%)
			const double rawArea   = std::fabs( SignedArea( rings[outerIndex] ) );
			const double tolerance = squaringTolerance( rawArea, metre );
			if ( std::fabs( std::fabs( SignedArea( outer ) ) - rawArea ) > tolerance * rawArea
			     || shapeChanged( rings[outerIndex], outer, ownRing, cs, tolerance, metre, theta ) )
			{
				if ( ownRing.size() >= 3 && !selfIntersects( ownRing ) )
				{
					outer         = removeCollinear( ownRing, cs * 0.05 );
					b.squared     = false;
					b.rightAngled = false;
					regular.clear();
				}
			}
		}
		b.outer             = outer;
		b.rawCorners        = rings[outerIndex].size();
		b.simplifiedCorners = lastSimplified ? lastSimplified : outer.size();
		b.rawArea           = std::fabs( SignedArea( rings[outerIndex] ) );
		b.wallsOnlyShare    = keptCells[static_cast<size_t>( b.label )] > 0
		                          ? static_cast<double>( filledOf[static_cast<size_t>( b.label )] ) / keptCells[static_cast<size_t>( b.label )] : 0.0;

		double holesArea = 0.0;
		if ( !regular.empty() && params.edges == 0 )
		{
			for ( size_t i = 1; i < regular.size(); ++i )
			{
				holesArea += std::fabs( SignedArea( regular[i] ) );
				b.holes.push_back( regular[i] );
				++stats.courtyards;
			}
			rings.clear(); // the holes came with the regular outline
		}
		for ( size_t i = 0; i < rings.size(); ++i )
		{
			if ( i == outerIndex )
			{
				continue;
			}
			const double a = -SignedArea( rings[i] );
			if ( a < params.holeArea )
			{
				continue; // a pinhole left after the cleaning
			}
			Ring hole;
			if ( params.edges == 0 && params.smoothing == 0 )
			{
				hole = simplifyRing( rings[i], tol );
				if ( params.square )
				{
					square( hole, theta );
					hole = removeCollinear( hole, cs * 0.05 );
				}
			}
			else
			{
				bool holeSquared = false;
				hole = shape( rings[i], false, theta, holeSquared );
			}
			holesArea += std::fabs( SignedArea( hole ) );
			b.holes.push_back( hole );
			++stats.courtyards;
		}

		b.area      = std::fabs( SignedArea( b.outer ) ) - holesArea;
		b.perimeter = ringLength( b.outer );
		buildings.push_back( std::move( b ) );
	}

	return buildings;
}

// eaves (Envelope): a wall reaches down to within 2 m of the ground; the wall line is looked for up
// to 2 m inside the outermost line, along at least 35% of the side, and what lies outside it may
// have at most 30% wall-reaching cells (tested on Sample-Layout against the boss's outlines)
static const double kEaveLow = 2.0, kEaveReach = 2.0, kEaveShare = 0.35, kEaveOuterLow = 0.3;

Ring Envelope( const std::vector<int>& labels, int label,
               const std::vector<float>& topAbove, const std::vector<unsigned char>& groundSeen,
               int cols, int rows, double originX, double originY, double cs,
               double unit, double minHeight, double* buildingHeight, const std::vector<float>* lowAbove, bool wallsOnly )
{
	const size_t n = static_cast<size_t>( cols ) * rows;
	if ( lowAbove && lowAbove->size() != n ) lowAbove = nullptr;
	if ( labels.size() != n || topAbove.size() != n || cs <= 0.0 )
	{
		return Ring();
	}
	const double metre  = ( unit > 0.0 ) ? unit : 1.0;
	const int    reach  = std::max( 1, static_cast<int>( std::lround( metre / cs ) ) ); // 1 m in cells

	// the building's window, with room around it
	int x0 = cols, y0 = rows, x1 = -1, y1 = -1;
	for ( int y = 0; y < rows; ++y )
	{
		for ( int x = 0; x < cols; ++x )
		{
			if ( labels[static_cast<size_t>( y ) * cols + x] == label )
			{
				x0 = std::min( x0, x ); x1 = std::max( x1, x );
				y0 = std::min( y0, y ); y1 = std::max( y1, y );
			}
		}
	}
	if ( x1 < 0 )
	{
		return Ring();
	}
	const int pad = 3 * reach + 2;
	x0 = std::max( 0, x0 - pad ); y0 = std::max( 0, y0 - pad );
	x1 = std::min( cols - 1, x1 + pad ); y1 = std::min( rows - 1, y1 + pad );
	const int w = x1 - x0 + 1, h = y1 - y0 + 1;
	const size_t m = static_cast<size_t>( w ) * h;
	auto global = [&]( int lx, int ly ) { return static_cast<size_t>( y0 + ly ) * cols + ( x0 + lx ); };

	std::vector<unsigned char> core( m, 0 );
	for ( int ly = 0; ly < h; ++ly )
		for ( int lx = 0; lx < w; ++lx )
			core[static_cast<size_t>( ly ) * w + lx] = ( labels[global( lx, ly )] == label ) ? 1 : 0;
	std::vector<unsigned char> near( core );
	for ( int i = 0; i < reach; ++i ) dilate( near, w, h ); // the wall faces, just outside the cells

	// the building's height: its top points, leaving out masts and antennas
	std::vector<float> tops;
	for ( int ly = 0; ly < h; ++ly )
		for ( int lx = 0; lx < w; ++lx )
		{
			const float v = topAbove[global( lx, ly )];
			if ( near[static_cast<size_t>( ly ) * w + lx] && !isNaN( v ) ) tops.push_back( v );
		}
	if ( tops.size() < 20 )
	{
		return Ring();
	}
	const size_t k = static_cast<size_t>( 0.98 * ( tops.size() - 1 ) );
	std::nth_element( tops.begin(), tops.begin() + static_cast<long>( k ), tops.end() );
	const double H = tops[k];
	if ( buildingHeight ) *buildingHeight = H;
	const double threshold = std::max( minHeight, 0.5 * H );

	// the upper walls and the roof
	std::vector<unsigned char> up( m, 0 );
	for ( int ly = 0; ly < h; ++ly )
		for ( int lx = 0; lx < w; ++lx )
		{
			const size_t i = static_cast<size_t>( ly ) * w + lx;
			const float  v = topAbove[global( lx, ly )];
			up[i] = ( near[i] && !isNaN( v ) && v >= threshold ) ? 1 : 0;
		}
	// wall pieces joined; poles and single tree tops dropped
	std::vector<unsigned char> joined( up );
	for ( int i = 0; i < reach; ++i ) dilate( joined, w, h );
	for ( int i = 0; i < reach; ++i ) erode( joined, w, h );
	std::vector<int> parts;
	const int count = labelParts( joined, w, h, []( size_t, size_t ) { return true; }, parts );
	if ( count == 0 )
	{
		return Ring();
	}
	std::vector<size_t> sizes( count + 1, 0 );
	for ( int p : parts ) if ( p ) ++sizes[p];
	const size_t largest = *std::max_element( sizes.begin() + 1, sizes.end() );
	const size_t keepMin = std::max( static_cast<size_t>( std::ceil( 8.0 * metre * metre / ( cs * cs ) ) ), largest / 10 );
	std::vector<unsigned char> keep( m, 0 );
	for ( size_t i = 0; i < m; ++i )
	{
		// the building itself (filled inside included), and its upper walls where they belong to a
		// part that matters
		keep[i] = ( core[i] || ( parts[i] && sizes[parts[i]] >= keepMin && up[i] ) ) ? 1 : 0;
	}
	// a building seen only as walls: poles, lamp arms and trees standing against it (or joined to its cells)
	// are thin; what is under 2 m wide is taken off before the outline is drawn round it - its corners would
	// pull the envelope out over the street (the TSS indoor/outdoor scan). A wing of the building is wider.
	// The thin pieces taken off are small (a pole, a lamp arm, a tree's edge: a few square metres) and stick out
	// more than 1.5 m: a corner of the building that is not square to the grid also escapes the (square) opening,
	// but only by a metre or so, and stays - as do the long walls of a wing that was not filled in.
	if ( wallsOnly )
	{
		std::vector<unsigned char> opened( keep );
		for ( int i = 0; i < reach; ++i ) erode( opened, w, h );
		for ( int i = 0; i < reach; ++i ) dilate( opened, w, h );
		std::vector<unsigned char> around( opened ); // within 1.5 m of what the opening kept
		const int aroundCells = std::max( reach + 1, static_cast<int>( std::lround( 1.5 * metre / cs ) ) );
		for ( int i = 0; i < aroundCells; ++i ) dilate( around, w, h );
		std::vector<unsigned char> thin( m, 0 );
		for ( size_t i = 0; i < m; ++i ) thin[i] = ( keep[i] && !opened[i] ) ? 1 : 0;
		std::vector<int> pieces;
		const int pieceCount = labelParts( thin, w, h, []( size_t, size_t ) { return true; }, pieces );
		std::vector<size_t> pieceSize( static_cast<size_t>( pieceCount ) + 1, 0 );
		std::vector<unsigned char> farOut( static_cast<size_t>( pieceCount ) + 1, 0 );
		for ( size_t i = 0; i < m; ++i )
		{
			if ( !pieces[i] ) continue;
			++pieceSize[static_cast<size_t>( pieces[i] )];
			if ( !around[i] ) farOut[static_cast<size_t>( pieces[i] )] = 1;
		}
		const size_t small = static_cast<size_t>( std::ceil( 6.0 * metre * metre / ( cs * cs ) ) );
		for ( size_t i = 0; i < m; ++i )
		{
			if ( pieces[i] && pieceSize[static_cast<size_t>( pieces[i] )] < small && farOut[static_cast<size_t>( pieces[i] )] ) keep[i] = 0;
		}
	}
	Ring corners;
	for ( int ly = 0; ly < h; ++ly )
		for ( int lx = 0; lx < w; ++lx )
		{
			if ( !keep[static_cast<size_t>( ly ) * w + lx] ) continue;
			const double cx = originX + ( x0 + lx ) * cs, cy = originY + ( y0 + ly ) * cs;
			corners.push_back( { cx, cy } );           corners.push_back( { cx + cs, cy } );
			corners.push_back( { cx, cy + cs } );      corners.push_back( { cx + cs, cy + cs } );
		}
	if ( corners.size() < 12 )
	{
		return Ring();
	}
	Ring hull = convexHull( corners );
	if ( hull.size() < 3 )
	{
		return Ring();
	}

	// overhangs, canopies and steps stick out square to the walls in short pieces, while a wall
	// runs along most of its side. Along each of the building's four main directions the envelope
	// stops at the outermost line that is occupied along at least 35% of that side. Corners and
	// diagonal sides still come from the envelope itself.
	{
		Ring   rectangle;
		double length = 0.0, width = 0.0;
		if ( minimumRectangle( hull, rectangle, length, width ) > 0.0 && rectangle.size() == 4 )
		{
			const double ux0 = rectangle[1].x - rectangle[0].x, uy0 = rectangle[1].y - rectangle[0].y;
			const double len = std::hypot( ux0, uy0 );
			if ( len > 0.0 )
			{
				const double ux = ux0 / len, uy = uy0 / len;
				const double dirs[4][2] = { { ux, uy }, { -ux, -uy }, { -uy, ux }, { uy, -ux } };
				for ( const auto& d : dirs )
				{
					// every kept cell: how far out along d, and where along the side
					const double ax = -d[1], ay = d[0];
					double dmin = std::numeric_limits<double>::max(), dmax = -dmin, amin = dmin, amax = -dmin;
					std::vector<std::pair<double, double>> cellsDA;
					for ( int ly = 0; ly < h; ++ly )
						for ( int lx = 0; lx < w; ++lx )
						{
							if ( !keep[static_cast<size_t>( ly ) * w + lx] ) continue;
							const double cx = originX + ( x0 + lx + 0.5 ) * cs, cy = originY + ( y0 + ly + 0.5 ) * cs;
							const double dd = cx * d[0] + cy * d[1], aa = cx * ax + cy * ay;
							cellsDA.emplace_back( dd, aa );
							dmin = std::min( dmin, dd ); dmax = std::max( dmax, dd );
							amin = std::min( amin, aa ); amax = std::max( amax, aa );
						}
					const int depthBins = static_cast<int>( ( dmax - dmin ) / cs ) + 1;
					const int alongBins = static_cast<int>( ( amax - amin ) / cs ) + 1;
					if ( depthBins < 4 || alongBins < 4 ) continue;
					// occupancy along the side, for each depth, looking inwards from the outermost
					std::vector<std::vector<unsigned char>> occupied( static_cast<size_t>( depthBins ) );
					for ( const auto& c : cellsDA )
					{
						const int db = std::min( depthBins - 1, static_cast<int>( ( dmax - c.first ) / cs ) );
						if ( occupied[db].empty() ) occupied[db].assign( static_cast<size_t>( alongBins ), 0 );
						occupied[db][std::min( alongBins - 1, static_cast<int>( ( c.second - amin ) / cs ) )] = 1;
					}
					// a wall 2 cells thick counts as one line: the depth and the one inside it together
					int wallBin = -1;
					for ( int db = 0; db < depthBins && wallBin < 0; ++db )
					{
						size_t along = 0;
						for ( int ab = 0; ab < alongBins; ++ab )
						{
							const bool here = !occupied[db].empty() && occupied[db][ab];
							const bool next = db + 1 < depthBins && !occupied[db + 1].empty() && occupied[db + 1][ab];
							along += ( here || next ) ? 1 : 0;
						}
						if ( along >= 0.35 * alongBins ) wallBin = db;
					}
					if ( wallBin < 0 ) continue;
					// eaves: the roof reaches past the walls all along a side, so its line is occupied
					// along the whole side too. A wall reaches down to near the ground, an eave does not:
					// when the lines outside a wall-reaching line within 2 m are roof only, the side
					// is drawn on the wall
					if ( lowAbove )
					{
						const double reachDown = std::min( kEaveLow * metre, 0.5 * H );
						std::vector<std::vector<unsigned char>> low( static_cast<size_t>( depthBins ) );
						std::vector<size_t> perDepth( static_cast<size_t>( depthBins ), 0 ), lowPerDepth( perDepth );
						for ( int ly = 0; ly < h; ++ly )
							for ( int lx = 0; lx < w; ++lx )
							{
								if ( !keep[static_cast<size_t>( ly ) * w + lx] ) continue;
								const double cx = originX + ( x0 + lx + 0.5 ) * cs, cy = originY + ( y0 + ly + 0.5 ) * cs;
								const double dd = cx * d[0] + cy * d[1], aa = cx * ax + cy * ay;
								const int db = std::min( depthBins - 1, static_cast<int>( ( dmax - dd ) / cs ) );
								++perDepth[static_cast<size_t>( db )];
								const float lo = ( *lowAbove )[global( lx, ly )];
								if ( isNaN( lo ) || lo >= reachDown ) continue;
								++lowPerDepth[static_cast<size_t>( db )];
								if ( low[db].empty() ) low[db].assign( static_cast<size_t>( alongBins ), 0 );
								low[db][std::min( alongBins - 1, static_cast<int>( ( aa - amin ) / cs ) )] = 1;
							}
						const int maxIn = static_cast<int>( std::lround( kEaveReach * metre / cs ) );
						int lowBin = -1;
						for ( int db = wallBin; db < depthBins && db <= wallBin + maxIn && lowBin < 0; ++db )
						{
							size_t along = 0;
							for ( int ab = 0; ab < alongBins; ++ab )
							{
								const bool here = !low[db].empty() && low[db][ab];
								const bool next = db + 1 < depthBins && !low[db + 1].empty() && low[db + 1][ab];
								along += ( here || next ) ? 1 : 0;
							}
							if ( along >= kEaveShare * alongBins ) lowBin = db;
						}
						if ( lowBin > wallBin )
						{
							// only when what lies outside really is roof: few low cells there
							size_t outer = 0, outerLow = 0;
							for ( int db = wallBin; db < lowBin; ++db ) { outer += perDepth[static_cast<size_t>( db )]; outerLow += lowPerDepth[static_cast<size_t>( db )]; }
							if ( outer > 0 && outerLow <= kEaveOuterLow * outer ) wallBin = lowBin;
						}
					}
					if ( wallBin <= 0 ) continue; // the outermost line is the wall: nothing sticks out
					// cut the envelope at the wall line (the outer face of that line of cells)
					const double limit = dmax - wallBin * cs + 0.5 * cs;
					Ring clipped;
					for ( size_t a = 0; a < hull.size(); ++a )
					{
						const Point& p = hull[a];
						const Point& q = hull[( a + 1 ) % hull.size()];
						const double dp = p.x * d[0] + p.y * d[1] - limit, dq = q.x * d[0] + q.y * d[1] - limit;
						if ( dp <= 0.0 ) clipped.push_back( p );
						if ( ( dp < 0.0 && dq > 0.0 ) || ( dp > 0.0 && dq < 0.0 ) )
						{
							const double t = dp / ( dp - dq );
							clipped.push_back( { p.x + t * ( q.x - p.x ), p.y + t * ( q.y - p.y ) } );
						}
					}
					if ( clipped.size() >= 3 ) hull.swap( clipped );
				}
			}
		}
	}

	// faithful? what the envelope adds to the building must not be open ground
	std::vector<unsigned char> inside( m, 0 );
	size_t hullCells = 0;
	for ( int ly = 0; ly < h; ++ly )
		for ( int lx = 0; lx < w; ++lx )
		{
			const Point c{ originX + ( x0 + lx + 0.5 ) * cs, originY + ( y0 + ly + 0.5 ) * cs };
			bool in = false; // even-odd rule
			for ( size_t a = 0, b = hull.size() - 1; a < hull.size(); b = a++ )
			{
				if ( ( hull[a].y > c.y ) != ( hull[b].y > c.y )
				     && c.x < ( hull[b].x - hull[a].x ) * ( c.y - hull[a].y ) / ( hull[b].y - hull[a].y ) + hull[a].x )
					in = !in;
			}
			inside[static_cast<size_t>( ly ) * w + lx] = in ? 1 : 0;
			hullCells += in ? 1 : 0;
		}
	std::vector<unsigned char> building( m, 0 );
	for ( size_t i = 0; i < m; ++i ) building[i] = ( core[i] || keep[i] ) ? 1 : 0;
	dilate( building, w, h ); dilate( building, w, h );
	size_t openAdded = 0;
	if ( groundSeen.size() == n )
	{
		for ( int ly = 0; ly < h; ++ly )
			for ( int lx = 0; lx < w; ++lx )
			{
				const size_t i = static_cast<size_t>( ly ) * w + lx;
				if ( !inside[i] || building[i] ) continue;
				int seenAround = 0; // ground clearly seen: a few ground cells in the 3 x 3
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx )
					{
						const int gx = x0 + lx + dx, gy = y0 + ly + dy;
						if ( gx >= 0 && gy >= 0 && gx < cols && gy < rows && groundSeen[static_cast<size_t>( gy ) * cols + gx] ) ++seenAround;
					}
				if ( seenAround >= 4 ) ++openAdded;
			}
	}
	if ( hullCells == 0 || openAdded > 0.05 * hullCells )
	{
		return Ring();
	}
	Ring ring = removeCollinear( simplifyRing( hull, 0.2 * metre ), 0.01 * cs );
	if ( SignedArea( ring ) < 0.0 )
	{
		std::reverse( ring.begin(), ring.end() );
	}
	return ring;
}

size_t SnapToWalls( Ring& ringIn, const std::vector<Point>& points, double unit, double outside, double inside,
                    double minEdge, double maxTurn, std::vector<double>* moves, bool reshape, bool outermost, double edgeSpacing )
{
	const size_t n = ringIn.size();
	if ( moves ) moves->assign( n, std::numeric_limits<double>::quiet_NaN() );
	if ( n < 3 || points.empty() || unit <= 0.0 ) return 0;
	const double area0 = SignedArea( ringIn );
	if ( area0 == 0.0 ) return 0;
	// worked counter-clockwise (outward = right of each edge); edge i of r is edge original(i) of ringIn
	const bool flipped = area0 < 0.0;
	Ring r = ringIn;
	if ( flipped ) std::reverse( r.begin(), r.end() );
	auto original = [&]( size_t i ) { return flipped ? ( 2 * n - 2 - i ) % n : i; };

	struct Line
	{
		double px = 0.0, py = 0.0, dx = 1.0, dy = 0.0;
		bool   fitted = false;
		double shift = 0.0; // at the middle of the edge, + = outwards (m)
	};
	const double step = 0.5 * unit, fine = 0.025 * unit, coarse = 0.05 * unit, window = 0.5 * unit;
	std::vector<double> us, ds, rs;
	std::vector<std::pair<double, double>> near;
	// the points within 'reach' of the segment A -> B (bounding box only)
	auto around = [&]( const Point& A, const Point& B, double reach, std::vector<const Point*>& out )
	{
		out.clear();
		const double bx0 = std::min( A.x, B.x ) - reach, bx1 = std::max( A.x, B.x ) + reach;
		const double by0 = std::min( A.y, B.y ) - reach, by1 = std::max( A.y, B.y ) + reach;
		for ( const Point& p : points )
		{
			if ( p.x >= bx0 && p.x <= bx1 && p.y >= by0 && p.y <= by1 ) out.push_back( &p );
		}
	};
	std::vector<const Point*> local;
	// the wall along A -> B from 'out' outwards to 'in' inwards of it (m), if it was seen along enough of it
	auto fit = [&]( const Point& A, const Point& B, double out, double in, double minLength, double turnLimit, bool outerFace ) -> Line
	{
		Line line;
		const double L = std::hypot( B.x - A.x, B.y - A.y );
		line.px = A.x;
		line.py = A.y;
		if ( L <= 0.0 ) return line;
		const double ex = ( B.x - A.x ) / L, ey = ( B.y - A.y ) / L, nx = ey, ny = -ex;
		line.dx = ex;
		line.dy = ey;
		if ( L < minLength * unit ) return line;
		const double lo = -in * unit, hi = out * unit;
		const int coarseBins = std::max( 1, static_cast<int>( std::ceil( ( hi - lo ) / coarse ) ) );
		around( A, B, std::max( in, out ) * unit + step, local );
		near.clear();
		for ( const Point* p : local )
		{
			const double qx = p->x - A.x, qy = p->y - A.y;
			const double u = qx * ex + qy * ey, d = qx * nx + qy * ny;
			if ( u <= -step || u >= L + step || d <= lo || d >= hi ) continue;
			near.emplace_back( u, d );
		}
		if ( edgeSpacing > 0.0 )
		{
			// a roof's edge seen from above: every half metre along the edge, the outermost roof point (the second one
			// out, so a single stray point does not count) plus how far the second point out lies inside the edge on
			// average - 1.5 spacing^2 / the half metre (measured on real roofs cut along known lines, 0.2-0.4 m
			// spacings, within 4 cm; half a spacing, as before, put the edges of a 0.4 m scan 30 cm inside)
			if ( near.size() < 20 ) return line;
			const double beyond = std::min( 1.5 * edgeSpacing, 1.5 * edgeSpacing * edgeSpacing / step );
			const int slices = std::max( 1, static_cast<int>( std::ceil( L / step ) ) );
			std::vector<double> first( static_cast<size_t>( slices ), -1e30 ), second( static_cast<size_t>( slices ), -1e30 );
			std::vector<unsigned> inSlice( static_cast<size_t>( slices ), 0 );
			for ( const auto& ud : near )
			{
				if ( ud.first < 0.0 || ud.first >= L ) continue;
				const size_t k = static_cast<size_t>( std::min( slices - 1, static_cast<int>( ud.first / step ) ) );
				++inSlice[k];
				if ( ud.second > first[k] ) { second[k] = first[k]; first[k] = ud.second; }
				else if ( ud.second > second[k] ) second[k] = ud.second;
			}
			us.clear();
			ds.clear();
			for ( int k = 0; k < slices; ++k )
			{
				if ( inSlice[static_cast<size_t>( k )] < 3 || second[static_cast<size_t>( k )] < lo ) continue;
				if ( second[static_cast<size_t>( k )] + 0.5 * edgeSpacing >= hi - 0.25 * unit ) continue; // the roof (or something on it) runs on past the band: no edge seen here
				us.push_back( std::min( L, ( k + 0.5 ) * step ) );
				ds.push_back( second[static_cast<size_t>( k )] + beyond );
			}
		}
		if ( edgeSpacing <= 0.0 && near.size() < 100 ) return line;
		double d0 = 0.0;
		if ( edgeSpacing > 0.0 )
		{
			if ( us.empty() ) return line;
			rs.assign( ds.begin(), ds.end() );
			std::nth_element( rs.begin(), rs.begin() + static_cast<long>( rs.size() / 2 ), rs.end() );
			d0 = rs[rs.size() / 2];
		}
		else
		{
		// the densest surface along the whole edge (5 cm bins, three at a time)
		std::vector<size_t> hist( static_cast<size_t>( coarseBins ), 0 );
		for ( const auto& ud : near )
		{
			const int b = std::min( coarseBins - 1, std::max( 0, static_cast<int>( ( ud.second - lo ) / coarse ) ) );
			++hist[static_cast<size_t>( b )];
		}
		int bestBin = 0;
		size_t bestSum = 0;
		for ( int b = 0; b < coarseBins; ++b )
		{
			const size_t sum = hist[static_cast<size_t>( b )] + ( b > 0 ? hist[static_cast<size_t>( b - 1 )] : 0 ) + ( b + 1 < coarseBins ? hist[static_cast<size_t>( b + 1 )] : 0 );
			if ( sum > bestSum ) { bestSum = sum; bestBin = b; }
		}
		d0 = lo + ( bestBin + 0.5 ) * coarse;
		// where it lies every half metre along the edge (2.5 cm bins within half a metre of it; with
		// 'outermost', over the whole search band - each half metre on its own)
		const double wlo = outermost ? lo : d0 - window, whi = outermost ? hi : d0 + window;
		const int fineBins = std::max( 1, static_cast<int>( std::lround( ( whi - wlo ) / fine ) ) );
		const int slices = std::max( 1, static_cast<int>( std::ceil( L / step ) ) );
		std::vector<unsigned> fineHist( static_cast<size_t>( slices ) * fineBins, 0 ), inSlice( static_cast<size_t>( slices ), 0 );
		for ( const auto& ud : near )
		{
			if ( ud.first < 0.0 || ud.first >= L || ud.second <= wlo || ud.second >= whi ) continue;
			const int s = std::min( slices - 1, static_cast<int>( ud.first / step ) );
			const int b = std::min( fineBins - 1, std::max( 0, static_cast<int>( ( ud.second - wlo ) / fine ) ) );
			++fineHist[static_cast<size_t>( s ) * fineBins + b];
			++inSlice[static_cast<size_t>( s )];
		}
		us.clear();
		ds.clear();
		for ( int s = 0; s < slices; ++s )
		{
			if ( inSlice[static_cast<size_t>( s )] < 20 ) continue;
			const unsigned* h = &fineHist[static_cast<size_t>( s ) * fineBins];
			int j = static_cast<int>( std::max_element( h, h + fineBins ) - h );
			if ( h[j] < 8 ) continue;
			// the building's outer face: the outermost surface there with at least a third as many points
			// as the densest one (railings, a screen or cladding in front of the wall, the wall's outer skin
			// in front of its windows); a ledge or an air conditioner here and there has far fewer
			const unsigned floorCount = std::max( 8u, ( h[j] + 2 ) / 3 );
			for ( int k = fineBins - 1; k > j && outerFace; --k )
			{
				if ( h[k] >= floorCount ) { j = k; break; }
			}
			us.push_back( std::min( L, ( s + 0.5 ) * step ) );
			ds.push_back( wlo + ( j + 0.5 ) * fine );
		}
		}
		const size_t needed = std::max<size_t>( 3, static_cast<size_t>( std::ceil( 0.4 * L / step ) ) );
		if ( us.size() < needed ) return line;
		// a straight line through them, the ones off it left out - first those far from the middle one of
		// them (a mix of two surfaces is not averaged)
		std::vector<unsigned char> keep( us.size(), 1 );
		double a = 0.0, b = d0;
		{
			rs.assign( ds.begin(), ds.end() );
			std::nth_element( rs.begin(), rs.begin() + static_cast<long>( rs.size() / 2 ), rs.end() );
			const double mid = rs[rs.size() / 2];
			for ( double& v : rs ) v = std::fabs( v - mid );
			std::nth_element( rs.begin(), rs.begin() + static_cast<long>( rs.size() / 2 ), rs.end() );
			const double spread = std::max( 0.05 * unit, 1.4826 * rs[rs.size() / 2] );
			for ( size_t k = 0; k < us.size(); ++k ) keep[k] = std::fabs( ds[k] - mid ) < 3.0 * spread ? 1 : 0;
		}
		for ( int it = 0; it < 5; ++it )
		{
			double su = 0, sd = 0, suu = 0, sud = 0, m = 0;
			for ( size_t k = 0; k < us.size(); ++k )
			{
				if ( !keep[k] ) continue;
				su += us[k]; sd += ds[k]; suu += us[k] * us[k]; sud += us[k] * ds[k]; m += 1.0;
			}
			const double den = m * suu - su * su;
			if ( m < 3 || std::fabs( den ) < 1e-12 ) return line;
			a = ( m * sud - su * sd ) / den;
			b = ( sd - a * su ) / m;
			if ( it == 4 ) break;
			rs.clear();
			for ( size_t k = 0; k < us.size(); ++k ) if ( keep[k] ) rs.push_back( std::fabs( ds[k] - ( a * us[k] + b ) ) );
			std::nth_element( rs.begin(), rs.begin() + static_cast<long>( rs.size() / 2 ), rs.end() );
			const double spread = std::max( 0.03 * unit, 1.4826 * rs[rs.size() / 2] );
			size_t kept = 0;
			for ( size_t k = 0; k < us.size(); ++k )
			{
				keep[k] = std::fabs( ds[k] - ( a * us[k] + b ) ) < 2.5 * spread ? 1 : 0;
				kept += keep[k];
			}
			if ( kept < std::max<size_t>( 3, static_cast<size_t>( std::ceil( 0.3 * L / step ) ) ) ) return line;
		}
		if ( std::fabs( std::atan( a ) ) * 180.0 / PI > turnLimit ) return line;
		const double len = std::sqrt( 1.0 + a * a );
		line.px     = A.x + nx * b;
		line.py     = A.y + ny * b;
		line.dx     = ( ex + nx * a ) / len;
		line.dy     = ( ey + ny * a ) / len;
		line.fitted = true;
		line.shift  = ( b + a * 0.5 * L ) / unit;
		return line;
	};
	const double sinMin = std::sin( 10.0 * PI / 180.0 ), maxMove = std::max( 3.0, std::max( inside, outside ) + 0.5 ) * unit;
	auto meet = [&]( const Line& p, const Line& c, Point& X ) -> bool
	{
		const double cross = p.dx * c.dy - p.dy * c.dx;
		if ( std::fabs( cross ) <= sinMin ) return false;
		const double t = ( ( c.px - p.px ) * c.dy - ( c.py - p.py ) * c.dx ) / cross;
		X = { p.px + t * p.dx, p.py + t * p.dy };
		return true;
	};
	auto drop = [&]( const Point& c, const Line& l ) -> Point
	{
		const double t = ( c.x - l.px ) * l.dx + ( c.y - l.py ) * l.dy;
		return { l.px + t * l.dx, l.py + t * l.dy };
	};

	// every edge on its own
	struct Edge
	{
		size_t first = 0, last = 0; // its corners in r (last = first + 1 unless short edges were left out after it)
		Line   line;
	};
	std::vector<Edge> edges( n );
	size_t moved = 0;
	for ( size_t i = 0; i < n; ++i )
	{
		edges[i].first = i;
		edges[i].last  = ( i + 1 ) % n;
		edges[i].line  = fit( r[i], r[( i + 1 ) % n], outside, inside, minEdge, maxTurn, true );
		if ( edges[i].line.fitted )
		{
			++moved;
			if ( moves ) ( *moves )[original( i )] = edges[i].line.shift;
		}
	}
	if ( moved == 0 ) return 0;
	// short edges (up to 4 m in all) between two fitted walls, with no wall seen along them: where the outline
	// wandered round a corner that was not seen, or cut it at an angle. Left out when the two walls meet
	// near them - the corner is looked at again below. (Kept when there is something along most of one of
	// them, within 30 cm: a wall hidden in part, by a tree say, is still a wall)
	auto somethingAlong = [&]( const Point& A, const Point& B ) -> bool
	{
		const double L = std::hypot( B.x - A.x, B.y - A.y );
		if ( L <= 0.0 ) return false;
		const double ex = ( B.x - A.x ) / L, ey = ( B.y - A.y ) / L;
		const int slices = std::max( 1, static_cast<int>( std::ceil( L / step ) ) );
		std::vector<unsigned> cnt( static_cast<size_t>( slices ), 0 );
		around( A, B, 0.3 * unit, local );
		for ( const Point* p : local )
		{
			const double qx = p->x - A.x, qy = p->y - A.y;
			const double u = qx * ex + qy * ey, d = qx * ey - qy * ex;
			if ( u < 0.0 || u >= L || std::fabs( d ) > 0.3 * unit ) continue;
			++cnt[static_cast<size_t>( std::min( slices - 1, static_cast<int>( u / step ) ) )];
		}
		int seen = 0;
		for ( unsigned v : cnt ) seen += v >= 20 ? 1 : 0;
		return seen * 10 >= slices * 6;
	};
	{
		size_t start = 0;
		while ( !edges[start].line.fitted ) ++start;
		std::vector<Edge> kept;
		for ( size_t c = 0; c < n; )
		{
			const size_t i = ( start + c ) % n;
			if ( edges[i].line.fitted ) { kept.push_back( edges[i] ); ++c; continue; }
			size_t runEnd = c;
			double length = 0.0;
			while ( runEnd < n && !edges[( start + runEnd ) % n].line.fitted )
			{
				const Edge& e = edges[( start + runEnd ) % n];
				length += std::hypot( r[e.last].x - r[e.first].x, r[e.last].y - r[e.first].y );
				++runEnd;
			}
			const Edge& before = kept.back();                 // fitted (the walk starts on a fitted edge)
			const Edge& after  = edges[( start + runEnd ) % n]; // fitted, or the first edge again
			Point X;
			bool  leaveOut = false;
			if ( length <= 4.0 * unit && after.line.fitted && meet( before.line, after.line, X ) )
			{
				for ( size_t k = c; k <= runEnd && !leaveOut; ++k )
				{
					const Point& v = r[edges[( start + k ) % n].first];
					leaveOut = std::hypot( X.x - v.x, X.y - v.y ) <= maxMove;
				}
				// (both walls moved far - set back under an overhang: the edge between them went with them)
				const bool bothFar = std::fabs( before.line.shift ) > 1.0 && std::fabs( after.line.shift ) > 1.0;
				for ( size_t k = c; k < runEnd && leaveOut && !bothFar; ++k )
				{
					// (an edge long enough to be fitted that was not: one shorter is a step of the outline - unless the
					// outline was fitted already, at another height: its short cut corners are kept where seen)
					const Edge& e = edges[( start + k ) % n];
					if ( ( !reshape || std::hypot( r[e.last].x - r[e.first].x, r[e.last].y - r[e.first].y ) >= minEdge * unit ) && somethingAlong( r[e.first], r[e.last] ) )
						leaveOut = false;
				}
			}
			if ( leaveOut ) kept.back().last = edges[( start + runEnd - 1 ) % n].last;
			else
			{
				for ( size_t k = c; k < runEnd; ++k ) kept.push_back( edges[( start + k ) % n] );
			}
			c = runEnd;
		}
		edges.swap( kept );
	}

	// two fitted walls in line (under 3 degrees apart, within 15 cm of each other where they meet): one wall,
	// fitted again from end to end
	for ( bool merged = true; merged && edges.size() > 3; )
	{
		merged = false;
		for ( size_t i = 0; i < edges.size() && edges.size() > 3; ++i )
		{
			const size_t j = ( i + 1 ) % edges.size();
			const Line& p = edges[i].line;
			const Line& c = edges[j].line;
			if ( !p.fitted || !c.fitted || p.dx * c.dx + p.dy * c.dy < std::cos( 3.0 * PI / 180.0 ) ) continue;
			const Point& corner = r[edges[j].first];
			const Point P1 = drop( corner, p ), P2 = drop( corner, c );
			if ( std::hypot( P1.x - P2.x, P1.y - P2.y ) > 0.15 * unit ) continue;
			const Line one = fit( r[edges[i].first], r[edges[j].last], outside, inside, minEdge, maxTurn, true );
			if ( !one.fitted ) continue;
			edges[i].line = one;
			edges[i].last = edges[j].last;
			edges.erase( edges.begin() + static_cast<long>( j ) );
			merged = true;
			break;
		}
	}

	// the corners: where two fitted walls meet (walls nearly in line, under 10 degrees apart, joined by a short
	// step); where a fitted wall meets an edge that stays, where their lines meet, or the corner dropped onto
	// the wall when they are nearly in line
	struct Corner
	{
		Point  at;
		bool   walls = false; // two fitted walls meet here
		size_t edge  = 0;     // the edge that starts here
	};
	std::vector<Corner> corners;
	size_t m = edges.size();
	auto buildCorners = [&]()
	{
		corners.clear();
		m = edges.size();
		for ( size_t i = 0; i < m; ++i )
		{
			const Line& p = edges[( i + m - 1 ) % m].line;
			const Line& c = edges[i].line;
			const Point& corner = r[edges[i].first];
			Point X;
			if ( !p.fitted && !c.fitted ) { corners.push_back( { corner, false, i } ); continue; }
			if ( p.fitted != c.fitted )
			{
				if ( meet( p, c, X ) && std::hypot( X.x - corner.x, X.y - corner.y ) <= 3.0 * unit )
					corners.push_back( { X, false, i } );
				else
				{
					// nearly in line, or meeting far off: the edge that stays keeps its corner, joined to the wall
					// by a short step
					const Point D = drop( corner, p.fitted ? p : c );
					if ( p.fitted ) corners.push_back( { D, false, i } );
					if ( std::hypot( D.x - corner.x, D.y - corner.y ) >= 0.05 * unit ) corners.push_back( { corner, false, i } );
					if ( c.fitted ) corners.push_back( { D, false, i } );
				}
				continue;
			}
			// near the corner - or near one of the corners left out with the short edges before it
			bool close = false;
			if ( meet( p, c, X ) )
			{
				for ( size_t v = ( edges[( i + m - 1 ) % m].first + 1 ) % n;; v = ( v + 1 ) % n )
				{
					close = close || std::hypot( X.x - r[v].x, X.y - r[v].y ) <= maxMove;
					if ( v == edges[i].first ) break;
				}
			}
			if ( close )
			{
				corners.push_back( { X, true, i } );
				continue;
			}
			const Point P1 = drop( corner, p ), P2 = drop( corner, c );
			if ( std::hypot( P1.x - P2.x, P1.y - P2.y ) < 0.05 * unit )
				corners.push_back( { { 0.5 * ( P1.x + P2.x ), 0.5 * ( P1.y + P2.y ) }, false, i } );
			else
			{
				corners.push_back( { P1, false, i } );
				corners.push_back( { P2, false, i } );
			}
		}
	};
	// an edge turned round or shrunk to nothing by the walls moved beside it (a short one between two walls
	// set back far) is left out, and the corners found again
	for ( size_t pass = 0; pass < n; ++pass )
	{
		buildCorners();
		if ( m <= 3 ) break;
		size_t worst = m;
		double worstLength = 0.0;
		bool   worstFitted = true;
		for ( size_t i = 0; i < m; ++i )
		{
			const Point* from = nullptr;
			const Point* to   = nullptr;
			for ( const Corner& co : corners ) if ( co.edge == i ) from = &co.at; // the last one there
			for ( const Corner& co : corners ) if ( co.edge == ( i + 1 ) % m ) { to = &co.at; break; }
			if ( !from || !to ) continue;
			const Line& l = edges[i].line;
			const double along = ( to->x - from->x ) * l.dx + ( to->y - from->y ) * l.dy;
			if ( along >= 0.05 * unit ) continue;
			// the unfitted ones go first, then the one turned round the most
			if ( worst == m || ( worstFitted && !l.fitted ) || ( worstFitted == l.fitted && along < worstLength ) )
			{
				worst = i;
				worstLength = along;
				worstFitted = l.fitted;
			}
		}
		if ( worst == m ) break;
		edges[( worst + m - 1 ) % m].last = edges[worst].last;
		edges.erase( edges.begin() + static_cast<long>( worst ) );
	}
	buildCorners(); // (for the edges as they are now)

	// a corner where two walls meet that is cut off in the scan (a corner splayed at an angle, as on a street
	// corner): both walls end short of it (40 cm or more) and the points carry on across between their ends.
	// The cut is fitted as a wall of its own, the corner replaced by two
	Ring out;
	const double slice = 0.25 * unit, near2 = 0.2 * unit;
	auto wallEnd = [&]( const Point& X, double dx, double dy, std::vector<const Point*>& pts, double& gap ) -> bool
	{
		// along the wall, back from the corner X (dx, dy pointing away from the corner): where its points stop
		const int nS = static_cast<int>( std::lround( 3.0 * unit / slice ) );
		std::vector<unsigned> cnt( static_cast<size_t>( nS ), 0 );
		for ( const Point* q : pts )
		{
			const double qx = q->x - X.x, qy = q->y - X.y;
			const double u = qx * dx + qy * dy, d = qx * dy - qy * dx;
			if ( u < 0.0 || u >= nS * slice || std::fabs( d ) > near2 ) continue;
			++cnt[static_cast<size_t>( std::min( nS - 1, static_cast<int>( u / slice ) ) )];
		}
		std::vector<unsigned> far( cnt.begin() + nS / 2, cnt.end() ); // 1.5 to 3 m from the corner
		std::nth_element( far.begin(), far.begin() + static_cast<long>( far.size() / 2 ), far.end() );
		const unsigned ref = far[far.size() / 2];
		if ( ref < 10 ) return false; // too few points to tell
		// walked from 3 m out towards the corner while the wall is as dense as a quarter of that far part (a tree
		// or a lamp at the corner is not)
		const unsigned enough = std::max( 3u, ref / 4 );
		int s = nS - 1;
		while ( s >= nS / 2 && cnt[static_cast<size_t>( s )] < enough ) --s; // (a window or a downpipe out there)
		if ( s < nS / 2 ) return false;
		int lastSeen = s;
		for ( ; s >= 0 && cnt[static_cast<size_t>( s )] >= enough; --s ) lastSeen = s;
		gap = lastSeen * slice;
		return true;
	};
	std::vector<const Point*> atCorner;
	for ( size_t k = 0; k < corners.size(); ++k )
	{
		const Corner& co = corners[k];
		if ( !co.walls || !reshape )
		{
			out.push_back( co.at );
			continue;
		}
		const Line& p = edges[( co.edge + m - 1 ) % m].line;
		const Line& c = edges[co.edge].line;
		// (both walls at least 3 m long)
		const Point& before = corners[( k + corners.size() - 1 ) % corners.size()].at;
		const Point& after  = corners[( k + 1 ) % corners.size()].at;
		if ( std::hypot( before.x - co.at.x, before.y - co.at.y ) < 3.0 * unit || std::hypot( after.x - co.at.x, after.y - co.at.y ) < 3.0 * unit )
		{
			out.push_back( co.at );
			continue;
		}
		around( co.at, co.at, 3.5 * unit, atCorner );
		double gapP = 0.0, gapC = 0.0;
		const bool cut = wallEnd( co.at, -p.dx, -p.dy, atCorner, gapP ) && wallEnd( co.at, c.dx, c.dy, atCorner, gapC )
		                 && gapP >= 0.4 * unit && gapC >= 0.4 * unit;
		if ( cut )
		{
			const Point P1{ co.at.x - gapP * p.dx, co.at.y - gapP * p.dy }, P2{ co.at.x + gapC * c.dx, co.at.y + gapC * c.dy };
			const Line splay = fit( P1, P2, 0.8, 0.8, 0.5, 30.0, false ); // (the walls' ends tell only roughly where it is)
			Point X1, X2;
			if ( splay.fitted && meet( p, splay, X1 ) && meet( splay, c, X2 ) && std::hypot( X1.x - P1.x, X1.y - P1.y ) <= 1.0 * unit
			     && std::hypot( X2.x - P2.x, X2.y - P2.y ) <= 1.0 * unit )
			{
				out.push_back( X1 );
				out.push_back( X2 );
				++moved;
				continue;
			}
		}
		out.push_back( co.at );
	}
	// tidy: no repeated points, no points along a straight line
	for ( bool changed = true; changed && out.size() > 3; )
	{
		changed = false;
		for ( size_t i = 0; i < out.size() && out.size() > 3; ++i )
		{
			const Point& a = out[( i + out.size() - 1 ) % out.size()];
			const Point& b = out[i];
			const Point& c = out[( i + 1 ) % out.size()];
			const double abx = b.x - a.x, aby = b.y - a.y, bcx = c.x - b.x, bcy = c.y - b.y;
			const double lab = std::hypot( abx, aby ), lbc = std::hypot( bcx, bcy );
			const bool repeated = lab < 0.02 * unit;
			const bool straight = lab > 0.0 && lbc > 0.0 && std::fabs( abx * bcy - aby * bcx ) < 0.005 * lab * lbc && abx * bcx + aby * bcy > 0.0;
			if ( repeated || straight )
			{
				out.erase( out.begin() + static_cast<long>( i ) );
				changed = true;
				--i;
			}
		}
	}
	const double area1 = SignedArea( out );
	if ( out.size() < 3 || area1 < 0.75 * std::fabs( area0 ) || area1 > 1.25 * std::fabs( area0 ) || selfIntersects( out ) )
	{
		if ( moves ) moves->assign( n, std::numeric_limits<double>::quiet_NaN() );
		return 0;
	}
	if ( flipped ) std::reverse( out.begin(), out.end() );
	ringIn.swap( out );
	return moved;
}

Ring FitSides( const std::vector<Point>& pts, double unit, double lambda, double snapDeg )
{
	const size_t n = pts.size();
	if ( n < 12 || unit <= 0.0 ) return Ring();
	const double pi = 3.14159265358979323846;
	// start at the sharpest turn, so the run's two ends meet at a corner
	auto dirAt = [&]( size_t i, int k ) { const Point& a = pts[( i + n - k ) % n]; const Point& b = pts[( i + k ) % n]; return std::atan2( b.y - a.y, b.x - a.x ); };
	size_t start = 0;
	double sharpest = -1.0;
	for ( size_t i = 0; i < n; ++i )
	{
		const Point& a = pts[( i + n - 3 ) % n];
		const Point& b = pts[i];
		const Point& c = pts[( i + 3 ) % n];
		double t = std::fabs( std::atan2( c.y - b.y, c.x - b.x ) - std::atan2( b.y - a.y, b.x - a.x ) );
		if ( t > pi ) t = 2.0 * pi - t;
		if ( t > sharpest ) { sharpest = t; start = i; }
	}
	( void )dirAt;
	// the run, closed (its first point repeated at the end), centred for the sums
	std::vector<Point> q( n + 1 );
	double mx = 0.0, my = 0.0;
	for ( const Point& p : pts ) { mx += p.x; my += p.y; }
	mx /= n;
	my /= n;
	for ( size_t i = 0; i <= n; ++i ) q[i] = { ( pts[( start + i ) % n].x - mx ) / unit, ( pts[( start + i ) % n].y - my ) / unit }; // metres
	const size_t m = q.size();
	std::vector<double> Sx( m + 1, 0.0 ), Sy( m + 1, 0.0 ), Sxx( m + 1, 0.0 ), Syy( m + 1, 0.0 ), Sxy( m + 1, 0.0 );
	for ( size_t i = 0; i < m; ++i )
	{
		Sx[i + 1]  = Sx[i] + q[i].x;
		Sy[i + 1]  = Sy[i] + q[i].y;
		Sxx[i + 1] = Sxx[i] + q[i].x * q[i].x;
		Syy[i + 1] = Syy[i] + q[i].y * q[i].y;
		Sxy[i + 1] = Sxy[i] + q[i].x * q[i].y;
	}
	// residual of the best line through q[i..j]
	auto cost = [&]( size_t i, size_t j ) -> double
	{
		const double c = static_cast<double>( j - i + 1 );
		const double sx = Sx[j + 1] - Sx[i], sy = Sy[j + 1] - Sy[i];
		const double cxx = Sxx[j + 1] - Sxx[i] - sx * sx / c, cyy = Syy[j + 1] - Syy[i] - sy * sy / c, cxy = Sxy[j + 1] - Sxy[i] - sx * sy / c;
		const double tr = cxx + cyy, det = cxx * cyy - cxy * cxy;
		return std::max( 0.0, 0.5 * tr - std::sqrt( std::max( 0.0, 0.25 * tr * tr - det ) ) );
	};
	const size_t minPts = 4;
	std::vector<double> best( m, std::numeric_limits<double>::max() );
	std::vector<size_t> prev( m, 0 );
	best[0] = 0.0;
	for ( size_t j = minPts - 1; j < m; ++j )
	{
		for ( size_t i = 0; i + minPts - 1 <= j; ++i )
		{
			if ( best[i] == std::numeric_limits<double>::max() ) continue;
			const double c = best[i] + cost( i, j ) + lambda;
			if ( c < best[j] ) { best[j] = c; prev[j] = i; }
		}
	}
	if ( best[m - 1] == std::numeric_limits<double>::max() ) return Ring();
	std::vector<size_t> cuts( 1, m - 1 );
	while ( cuts.back() > 0 ) cuts.push_back( prev[cuts.back()] );
	std::reverse( cuts.begin(), cuts.end() );
	struct Side { double px, py, ux, uy, len; size_t a, b; };
	std::vector<Side> sides;
	auto fit = [&]( size_t a, size_t b ) -> Side
	{
		const double c = static_cast<double>( b - a + 1 );
		const double sx = Sx[b + 1] - Sx[a], sy = Sy[b + 1] - Sy[a];
		const double cxx = Sxx[b + 1] - Sxx[a] - sx * sx / c, cyy = Syy[b + 1] - Syy[a] - sy * sy / c, cxy = Sxy[b + 1] - Sxy[a] - sx * sy / c;
		double ang = 0.5 * std::atan2( 2.0 * cxy, cxx - cyy );
		double ux = std::cos( ang ), uy = std::sin( ang );
		if ( ( q[b].x - q[a].x ) * ux + ( q[b].y - q[a].y ) * uy < 0.0 ) { ux = -ux; uy = -uy; }
		return { sx / c, sy / c, ux, uy, std::hypot( q[b].x - q[a].x, q[b].y - q[a].y ), a, b };
	};
	for ( size_t k = 0; k + 1 < cuts.size(); ++k ) sides.push_back( fit( cuts[k], cuts[k + 1] ) );
	if ( sides.size() < 3 ) return Ring();
	// the main directions: peaks of the sides' directions (folded to 0..180 degrees), weighted by length squared
	std::vector<double> hist( 180, 0.0 );
	for ( const Side& sd : sides )
	{
		if ( sd.len < 3.0 ) continue;
		double a = std::atan2( sd.uy, sd.ux ) * 180.0 / pi;
		a = std::fmod( a + 360.0, 180.0 );
		for ( int d = -6; d <= 6; ++d ) hist[static_cast<size_t>( ( static_cast<int>( a ) + d + 180 ) % 180 )] += sd.len * sd.len * std::exp( -0.5 * ( d / 2.5 ) * ( d / 2.5 ) );
	}
	std::vector<double> dirs;
	{
		std::vector<double> h = hist;
		const double top = *std::max_element( h.begin(), h.end() );
		while ( top > 0.0 && dirs.size() < 4 )
		{
			const size_t p = static_cast<size_t>( std::max_element( h.begin(), h.end() ) - h.begin() );
			if ( h[p] < 0.08 * top ) break;
			// the length-weighted mean direction of the sides near the peak
			double cs = 0.0, sn = 0.0;
			for ( const Side& sd : sides )
			{
				double a = std::fmod( std::atan2( sd.uy, sd.ux ) * 180.0 / pi + 360.0, 180.0 );
				double d = std::fmod( a - p + 270.0, 180.0 ) - 90.0;
				if ( std::fabs( d ) <= 8.0 && sd.len >= 1.0 ) { cs += sd.len * std::cos( 2.0 * a * pi / 180.0 ); sn += sd.len * std::sin( 2.0 * a * pi / 180.0 ); }
			}
			dirs.push_back( ( cs == 0.0 && sn == 0.0 ) ? static_cast<double>( p ) : std::fmod( std::atan2( sn, cs ) * 90.0 / pi + 180.0, 180.0 ) );
			for ( int d = -15; d <= 15; ++d ) h[static_cast<size_t>( ( static_cast<int>( p ) + d + 180 ) % 180 )] = 0.0;
		}
		if ( !dirs.empty() )
		{
			const double perp = std::fmod( dirs.front() + 90.0, 180.0 );
			bool have = false;
			for ( double d : dirs ) have = have || std::fabs( std::fmod( perp - d + 270.0, 180.0 ) - 90.0 ) <= 8.0;
			if ( !have ) dirs.push_back( perp );
		}
	}
	// each side turned onto a main direction near it, and set where most of its points lie
	for ( Side& sd : sides )
	{
		double a = std::atan2( sd.uy, sd.ux ) * 180.0 / pi;
		for ( double d : dirs )
		{
			const double dd = std::fmod( std::fmod( a, 180.0 ) - d + 450.0, 180.0 ) - 90.0;
			if ( std::fabs( dd ) <= snapDeg )
			{
				a -= dd;
				sd.ux = std::cos( a * pi / 180.0 );
				sd.uy = std::sin( a * pi / 180.0 );
				break;
			}
		}
		const double nx = sd.uy, ny = -sd.ux;
		std::vector<double> off;
		for ( size_t i = sd.a; i <= sd.b; ++i ) off.push_back( ( q[i].x - sd.px ) * nx + ( q[i].y - sd.py ) * ny );
		std::nth_element( off.begin(), off.begin() + static_cast<long>( off.size() / 2 ), off.end() );
		sd.px += nx * off[off.size() / 2];
		sd.py += ny * off[off.size() / 2];
	}
	// sides nearly in line joined
	for ( size_t i = 0; i < sides.size() && sides.size() > 3; )
	{
		Side& a = sides[i];
		const Side& b = sides[( i + 1 ) % sides.size()];
		const double cr = std::fabs( a.ux * b.uy - a.uy * b.ux ), dot = a.ux * b.ux + a.uy * b.uy;
		const double off = ( b.px - a.px ) * a.uy - ( b.py - a.py ) * a.ux;
		if ( cr < std::sin( 4.0 * pi / 180.0 ) && dot > 0.0 && std::fabs( off ) < 0.4 )
		{
			const Side keep = a.len >= b.len ? a : b;
			const double la = a.len, lb = b.len;
			Side merged = keep;
			merged.px = ( a.px * la + b.px * lb ) / ( la + lb );
			merged.py = ( a.py * la + b.py * lb ) / ( la + lb );
			// back onto the kept direction through the length-weighted middle
			merged.len = la + lb;
			merged.a = a.a;
			merged.b = b.b;
			if ( i + 1 < sides.size() ) { sides[i] = merged; sides.erase( sides.begin() + static_cast<long>( i + 1 ) ); }
			else { sides[0] = merged; sides.pop_back(); }
			continue;
		}
		++i;
	}
	if ( sides.size() < 3 ) return Ring();
	// the corners
	Ring out;
	for ( size_t i = 0; i < sides.size(); ++i )
	{
		const Side& a = sides[( i + sides.size() - 1 ) % sides.size()];
		const Side& b = sides[i];
		const Point v = q[b.a]; // the corner seen
		const double cr = a.ux * b.uy - a.uy * b.ux;
		bool step = std::fabs( cr ) < std::sin( 20.0 * pi / 180.0 );
		Point c{ 0.0, 0.0 };
		if ( !step )
		{
			const double dx = b.px - a.px, dy = b.py - a.py, ta = ( dx * b.uy - dy * b.ux ) / cr;
			c = { a.px + a.ux * ta, a.py + a.uy * ta };
			step = std::hypot( c.x - v.x, c.y - v.y ) > 2.5;
		}
		if ( step )
		{
			const double ta = ( v.x - a.px ) * a.ux + ( v.y - a.py ) * a.uy, tb = ( v.x - b.px ) * b.ux + ( v.y - b.py ) * b.uy;
			out.push_back( { a.px + a.ux * ta, a.py + a.uy * ta } );
			out.push_back( { b.px + b.ux * tb, b.py + b.uy * tb } );
		}
		else
			out.push_back( c );
	}
	// back to grid units; repeated points dropped
	Ring ring;
	for ( const Point& p : out )
	{
		const Point g{ p.x * unit + mx, p.y * unit + my };
		if ( ring.empty() || std::hypot( g.x - ring.back().x, g.y - ring.back().y ) > 0.05 * unit ) ring.push_back( g );
	}
	while ( ring.size() > 3 && std::hypot( ring.front().x - ring.back().x, ring.front().y - ring.back().y ) <= 0.05 * unit ) ring.pop_back();
	if ( ring.size() < 3 || SignedArea( ring ) <= 0.0 || selfIntersects( ring ) ) return Ring();
	return ring;
}

Ring SimplifyRing( const Ring& ring, double tolerance )
{
	if ( ring.size() < 4 ) return ring;
	Ring out = simplifyRing( removeCollinear( ring, 0.01 * tolerance ), tolerance );
	return out.size() >= 3 ? out : ring;
}

Ring TraceEdge( const std::vector<Point>& pts, double unit, double tolerance )
{
	const size_t n = pts.size();
	if ( n < 6 || unit <= 0.0 ) return Ring();
	// each point's sideways offset from the line through its neighbours two back and two on, replaced by the median of
	// the five around it: one point jumped onto a bit of wall or eave beside the others comes back into line
	std::vector<double> off( n, 0.0 );
	std::vector<Point>  base( n );
	for ( size_t i = 0; i < n; ++i )
	{
		const Point& a = pts[( i + n - 2 ) % n];
		const Point& b = pts[( i + 2 ) % n];
		const double L = std::hypot( b.x - a.x, b.y - a.y );
		if ( L <= 1e-9 ) { base[i] = pts[i]; continue; }
		const double ux = ( b.x - a.x ) / L, uy = ( b.y - a.y ) / L;
		const double along = ( pts[i].x - a.x ) * ux + ( pts[i].y - a.y ) * uy;
		base[i] = { a.x + ux * along, a.y + uy * along };
		off[i]  = ( pts[i].x - a.x ) * uy - ( pts[i].y - a.y ) * ux; // to the right
	}
	Ring smoothed( n );
	for ( size_t i = 0; i < n; ++i )
	{
		double w[5];
		for ( int k = -2; k <= 2; ++k ) w[k + 2] = off[( i + n + k ) % n];
		std::sort( w, w + 5 );
		const Point& a = pts[( i + n - 2 ) % n];
		const Point& b = pts[( i + 2 ) % n];
		const double L = std::hypot( b.x - a.x, b.y - a.y );
		if ( L <= 1e-9 ) { smoothed[i] = pts[i]; continue; }
		const double ux = ( b.x - a.x ) / L, uy = ( b.y - a.y ) / L;
		smoothed[i] = { base[i].x + uy * w[2], base[i].y - ux * w[2] };
	}
	// the small loops the moving makes (at an inside corner two walls' points cross each other): where two sides cross,
	// the shorter way round between them is cut out and the crossing is the corner - up to a tenth of the ring at a time
	for ( size_t pass = 0; pass < n; ++pass )
	{
		const size_t m = smoothed.size();
		if ( m < 4 ) return Ring();
		bool   found = false;
		size_t bi = 0, bj = 0;
		for ( size_t i = 0; i < m && !found; ++i )
			for ( size_t j = i + 2; j < m; ++j )
			{
				if ( i == 0 && j == m - 1 ) continue;
				if ( segmentsCross( smoothed[i], smoothed[( i + 1 ) % m], smoothed[j], smoothed[( j + 1 ) % m] ) ) { bi = i; bj = j; found = true; break; }
			}
		if ( !found ) break;
		const Point& a = smoothed[bi];
		const Point& b = smoothed[( bi + 1 ) % m];
		const Point& c = smoothed[bj];
		const Point& d = smoothed[( bj + 1 ) % m];
		const double den = ( b.x - a.x ) * ( d.y - c.y ) - ( b.y - a.y ) * ( d.x - c.x );
		const double t   = den != 0.0 ? ( ( c.x - a.x ) * ( d.y - c.y ) - ( c.y - a.y ) * ( d.x - c.x ) ) / den : 0.5;
		const Point  x{ a.x + ( b.x - a.x ) * t, a.y + ( b.y - a.y ) * t };
		// the vertices bi+1 .. bj lie on one arc, bj+1 .. bi on the other: drop the shorter arc
		const size_t inner = bj - bi, outer = m - inner;
		if ( std::min( inner, outer ) > m / 10 + 2 ) return Ring(); // not a small loop: the edge is tangled
		Ring next;
		if ( inner <= outer )
		{
			for ( size_t k = 0; k <= bi; ++k ) next.push_back( smoothed[k] );
			next.push_back( x );
			for ( size_t k = bj + 1; k < m; ++k ) next.push_back( smoothed[k] );
		}
		else
		{
			next.push_back( x );
			for ( size_t k = bi + 1; k <= bj; ++k ) next.push_back( smoothed[k] );
		}
		smoothed.swap( next );
	}
	Ring out = simplifyRing( smoothed, tolerance * unit );
	Ring ring;
	for ( const Point& p : out )
		if ( ring.empty() || std::hypot( p.x - ring.back().x, p.y - ring.back().y ) > 0.05 * unit ) ring.push_back( p );
	while ( ring.size() > 3 && std::hypot( ring.front().x - ring.back().x, ring.front().y - ring.back().y ) <= 0.05 * unit ) ring.pop_back();
	if ( ring.size() < 3 || SignedArea( ring ) <= 0.0 || selfIntersects( ring ) ) return Ring();
	return ring;
}

// ---- the edge snap both apps share (PostTerra's 3D method 8b, 18 Nov 2026) ----

size_t EdgeSnap( Ring& ring, const std::vector<Point>& points, double unit, double inside, double outside, double minMove,
                 double maxMove, double minSide, std::vector<double>* moves, bool stepwise )
{
	if ( moves ) moves->clear();
	const size_t n = ring.size();
	if ( n < 4 || points.size() < 30 || unit <= 0.0 ) return 0;
	const double area0 = SignedArea( ring );
	if ( area0 == 0.0 ) return 0;
	const double sign = area0 > 0.0 ? 1.0 : -1.0; // counter-clockwise: outwards is right of each edge
	const double tol = 3.0 * PI / 180.0;
	const double theta = mainDirection( ring );
	std::vector<double> ang( n );
	for ( size_t i = 0; i < n; ++i )
		ang[i] = std::atan2( ring[( i + 1 ) % n].y - ring[i].y, ring[( i + 1 ) % n].x - ring[i].x );
	auto sameWay = [&]( double a, double b ) { return std::fabs( std::remainder( a - b, 2.0 * PI ) ) <= tol; };
	auto onAxes = [&]( double a ) { const double d = std::fabs( std::remainder( a - theta, PI / 2.0 ) ); return d <= tol; };

	// the straight sides: runs of edges the same way, from an edge that turns from the one before
	size_t start = n;
	for ( size_t i = 0; i < n; ++i )
		if ( !sameWay( ang[( i + n - 1 ) % n], ang[i] ) ) { start = i; break; }
	if ( start == n ) return 0;
	struct Side
	{
		size_t first = 0, count = 0;      // its edges first .. first + count - 1, its vertices first .. first + count (mod n)
		double ax = 0.0, ay = 0.0, ex = 1.0, ey = 0.0, nx = 0.0, ny = -1.0, length = 0.0, shift = 0.0;
	};
	std::vector<Side> moved;
	std::vector<double> ds;
	for ( size_t k = 0; k < n; )
	{
		const size_t first = ( start + k ) % n;
		size_t count = 1;
		while ( k + count < n && sameWay( ang[first], ang[( first + count ) % n] ) ) ++count;
		k += count;
		const Point& A = ring[first];
		const Point& B = ring[( first + count ) % n];
		const double length = std::hypot( B.x - A.x, B.y - A.y );
		if ( length < minSide * unit ) continue;
		Side s;
		s.first = first; s.count = count; s.ax = A.x; s.ay = A.y; s.length = length;
		s.ex = ( B.x - A.x ) / length; s.ey = ( B.y - A.y ) / length;
		s.nx = sign * s.ey; s.ny = -sign * s.ex;
		if ( !onAxes( std::atan2( s.ey, s.ex ) ) ) continue; // an oblique side stays
		bool straight = true;
		for ( size_t j = 1; j < count && straight; ++j )
		{
			const Point& V = ring[( first + j ) % n];
			straight = std::fabs( ( V.x - A.x ) * s.nx + ( V.y - A.y ) * s.ny ) <= 0.1 * unit;
		}
		if ( !straight ) continue;
		// the points near it, 0.5 m from its ends; 30 or more, along half its length or more (half-metre steps)
		const double u0 = 0.5 * unit, u1 = length - 0.5 * unit, binSize = 0.5 * unit;
		if ( u1 <= u0 ) continue;
		std::vector<std::vector<double>> bins( static_cast<size_t>( ( u1 - u0 ) / binSize ) + 1 );
		ds.clear();
		for ( const Point& p : points )
		{
			const double px = p.x - A.x, py = p.y - A.y;
			const double u = px * s.ex + py * s.ey;
			if ( u < u0 || u > u1 ) continue;
			const double d = px * s.nx + py * s.ny;
			if ( d < -inside * unit || d > outside * unit ) continue;
			ds.push_back( d );
			bins[std::min( bins.size() - 1, static_cast<size_t>( ( u - u0 ) / binSize ) )].push_back( d );
		}
		size_t covered = 0;
		for ( const std::vector<double>& b : bins ) covered += b.empty() ? 0 : 1;
		if ( ds.size() < 30 || static_cast<double>( covered ) * binSize < 0.5 * ( u1 - u0 ) ) continue;
		auto outermost = []( std::vector<double>& v )
		{
			const size_t q = static_cast<size_t>( std::floor( 0.98 * static_cast<double>( v.size() - 1 ) ) );
			std::nth_element( v.begin(), v.begin() + static_cast<std::ptrdiff_t>( q ), v.end() );
			return v[q];
		};
		double shift = 0.0;
		if ( !stepwise )
			shift = outermost( ds ); // the 2 % outermost of them
		else
		{
			// a wall: the 2 % outermost in each half-metre step along it, and the side where most steps put it - a wall runs
			// all along, a column, a post or a car in front of it only here and there
			std::vector<double> steps;
			for ( std::vector<double>& b : bins )
				if ( b.size() >= 3 ) steps.push_back( outermost( b ) );
			if ( static_cast<double>( steps.size() ) * binSize < 0.5 * ( u1 - u0 ) ) continue;
			std::nth_element( steps.begin(), steps.begin() + static_cast<std::ptrdiff_t>( steps.size() / 2 ), steps.end() );
			shift = steps[steps.size() / 2];
		}
		if ( std::fabs( shift ) < minMove * unit || std::fabs( shift ) > maxMove * unit ) continue;
		s.shift = shift;
		moved.push_back( s );
	}
	if ( moved.empty() ) return 0;

	// everything on a moved side's line moves with it: its own vertices, and any other within 0.05 m of it along it
	Ring out = ring;
	const double onLine = 0.05 * unit;
	for ( const Side& s : moved )
	{
		for ( size_t v = 0; v < n; ++v )
		{
			const bool own = ( v + n - s.first ) % n <= s.count;
			const double px = ring[v].x - s.ax, py = ring[v].y - s.ay;
			const double u = px * s.ex + py * s.ey, d = px * s.nx + py * s.ny;
			if ( !own && ( std::fabs( d ) > onLine || u < -onLine || u > s.length + onLine ) ) continue;
			out[v].x += s.shift * s.nx;
			out[v].y += s.shift * s.ny;
		}
	}
	const double area1 = SignedArea( out );
	if ( area1 * area0 <= 0.0 || std::fabs( area1 - area0 ) > 0.25 * std::fabs( area0 ) || selfIntersects( out ) ) return 0;
	ring.swap( out );
	if ( moves )
		for ( const Side& s : moved ) moves->push_back( s.shift / unit );
	return moved.size();
}

// ---- filling a polygon with triangles (ear clipping, holes bridged into the outer ring) ----

namespace
{
	double cross2( const Point& o, const Point& a, const Point& b )
	{
		return ( a.x - o.x ) * ( b.y - o.y ) - ( a.y - o.y ) * ( b.x - o.x );
	}

	bool samePoint( const Point& a, const Point& b )
	{
		return a.x == b.x && a.y == b.y;
	}

	//! p strictly inside triangle abc (counter-clockwise), or on its edge but not at a corner
	bool inTriangle( const Point& a, const Point& b, const Point& c, const Point& p )
	{
		if ( samePoint( p, a ) || samePoint( p, b ) || samePoint( p, c ) ) return false;
		return cross2( a, b, p ) >= 0.0 && cross2( b, c, p ) >= 0.0 && cross2( c, a, p ) >= 0.0;
	}
}

Ring CleanRing( const Ring& ring, bool counterClockwise )
{
	Ring r;
	for ( const Point& p : ring )
		if ( r.empty() || !samePoint( p, r.back() ) ) r.push_back( p );
	while ( r.size() > 1 && samePoint( r.front(), r.back() ) ) r.pop_back();
	if ( r.size() >= 3 && ( SignedArea( r ) > 0.0 ) != counterClockwise ) std::reverse( r.begin(), r.end() );
	return r;
}

bool Triangulate( const Ring& outer, const std::vector<Ring>& holes, std::vector<Point>& vertices, std::vector<unsigned>& triangles )
{
	if ( outer.size() < 3 ) return false;
	// the vertices: the outer ring counter-clockwise, then each hole clockwise, without repeated points
	auto clean = []( const Ring& ring, bool counterClockwise ) { return CleanRing( ring, counterClockwise ); };
	std::vector<Point> verts;
	std::vector<size_t> loop; // the polygon being clipped, as indices into verts
	{
		const Ring o = clean( outer, true );
		if ( o.size() < 3 || SignedArea( o ) == 0.0 ) return false;
		for ( size_t i = 0; i < o.size(); ++i )
		{
			verts.push_back( o[i] );
			loop.push_back( i );
		}
	}
	// the holes, the rightmost first, each joined to the ring by a bridge from its rightmost point to a point of the
	// ring that is visible from it (the ring then runs in, round the hole and back out along the bridge)
	std::vector<std::vector<size_t>> holeIdx;
	for ( const Ring& h : holes )
	{
		const Ring r = clean( h, false );
		if ( r.size() < 3 || SignedArea( r ) == 0.0 ) continue;
		std::vector<size_t> idx;
		for ( const Point& p : r )
		{
			idx.push_back( verts.size() );
			verts.push_back( p );
		}
		holeIdx.push_back( idx );
	}
	std::sort( holeIdx.begin(), holeIdx.end(), [&]( const std::vector<size_t>& a, const std::vector<size_t>& b )
	{
		double ma = -std::numeric_limits<double>::max(), mb = ma;
		for ( size_t i : a ) ma = std::max( ma, verts[i].x );
		for ( size_t i : b ) mb = std::max( mb, verts[i].x );
		return ma > mb;
	} );
	for ( const std::vector<size_t>& hole : holeIdx )
	{
		size_t mi = 0;
		for ( size_t k = 1; k < hole.size(); ++k )
			if ( verts[hole[k]].x > verts[hole[mi]].x ) mi = k;
		const Point M = verts[hole[mi]];
		// the ring edge the ray to the right from M hits first
		double bestX = std::numeric_limits<double>::max();
		size_t hitEdge = loop.size();
		Point  I{ 0.0, 0.0 };
		for ( size_t k = 0; k < loop.size(); ++k )
		{
			const Point& a = verts[loop[k]];
			const Point& b = verts[loop[( k + 1 ) % loop.size()]];
			if ( ( a.y > M.y ) == ( b.y > M.y ) ) continue;
			const double x = a.x + ( M.y - a.y ) * ( b.x - a.x ) / ( b.y - a.y );
			if ( x >= M.x && x < bestX )
			{
				bestX = x; hitEdge = k; I = Point{ x, M.y };
			}
		}
		if ( hitEdge == loop.size() ) return false; // the hole is not inside the ring
		size_t pk = hitEdge; // the end of that edge further right, the bridge's candidate
		{
			const Point& a = verts[loop[hitEdge]];
			const Point& b = verts[loop[( hitEdge + 1 ) % loop.size()]];
			if ( b.x > a.x ) pk = ( hitEdge + 1 ) % loop.size();
		}
		// a reflex ring vertex inside the triangle M, I, P would be crossed by the bridge: take the one nearest the ray
		{
			const Point P = verts[loop[pk]];
			double bestTan = std::numeric_limits<double>::max(), bestDist = bestTan;
			size_t best = loop.size();
			for ( size_t k = 0; k < loop.size(); ++k )
			{
				const Point& prev = verts[loop[( k + loop.size() - 1 ) % loop.size()]];
				const Point& cur  = verts[loop[k]];
				const Point& next = verts[loop[( k + 1 ) % loop.size()]];
				if ( cross2( prev, cur, next ) >= 0.0 ) continue; // convex
				if ( !( cross2( M, I, P ) >= 0.0 ? inTriangle( M, I, P, cur ) : inTriangle( M, P, I, cur ) ) ) continue;
				const double dx = cur.x - M.x, dy = std::fabs( cur.y - M.y );
				const double tan = dx > 0.0 ? dy / dx : std::numeric_limits<double>::max();
				const double dist = dx * dx + dy * dy;
				if ( tan < bestTan || ( tan == bestTan && dist < bestDist ) )
				{
					bestTan = tan; bestDist = dist; best = k;
				}
			}
			if ( best != loop.size() ) pk = best;
		}
		std::vector<size_t> next( loop.begin(), loop.begin() + static_cast<long>( pk ) + 1 );
		for ( size_t k = 0; k <= hole.size(); ++k ) next.push_back( hole[( mi + k ) % hole.size()] ); // round the hole and back to M
		next.push_back( loop[pk] );
		next.insert( next.end(), loop.begin() + static_cast<long>( pk ) + 1, loop.end() );
		loop.swap( next );
	}
	// ear clipping
	std::vector<unsigned> tris;
	tris.reserve( 3 * loop.size() );
	size_t guard = 0;
	const size_t maxRounds = 2 * loop.size() + 16; // every round takes one vertex off
	while ( loop.size() > 3 && guard < maxRounds )
	{
		++guard;
		const size_t n = loop.size();
		bool clipped = false;
		for ( size_t k = 0; k < n && !clipped; ++k )
		{
			const size_t ip = ( k + n - 1 ) % n, in = ( k + 1 ) % n;
			const Point& a = verts[loop[ip]];
			const Point& b = verts[loop[k]];
			const Point& c = verts[loop[in]];
			const double cr = cross2( a, b, c );
			if ( cr < 0.0 ) continue; // reflex
			if ( cr == 0.0 )
			{
				loop.erase( loop.begin() + static_cast<long>( k ) ); // a point on a straight run (or a spike): no triangle
				clipped = true;
				break;
			}
			bool empty = true;
			for ( size_t j = 0; j < n && empty; ++j )
			{
				if ( j == ip || j == k || j == in ) continue;
				if ( inTriangle( a, b, c, verts[loop[j]] ) ) empty = false;
			}
			if ( !empty ) continue;
			tris.push_back( static_cast<unsigned>( loop[ip] ) );
			tris.push_back( static_cast<unsigned>( loop[k] ) );
			tris.push_back( static_cast<unsigned>( loop[in] ) );
			loop.erase( loop.begin() + static_cast<long>( k ) );
			clipped = true;
		}
		if ( !clipped )
		{
			// no clean ear (the polygon crosses itself somewhere): clip the sharpest convex corner anyway
			size_t best = n;
			double bestCr = 0.0;
			for ( size_t k = 0; k < n; ++k )
			{
				const double cr = cross2( verts[loop[( k + n - 1 ) % n]], verts[loop[k]], verts[loop[( k + 1 ) % n]] );
				if ( cr > bestCr ) { bestCr = cr; best = k; }
			}
			if ( best == n ) break;
			tris.push_back( static_cast<unsigned>( loop[( best + n - 1 ) % n] ) );
			tris.push_back( static_cast<unsigned>( loop[best] ) );
			tris.push_back( static_cast<unsigned>( loop[( best + 1 ) % n] ) );
			loop.erase( loop.begin() + static_cast<long>( best ) );
		}
	}
	if ( loop.size() == 3 && cross2( verts[loop[0]], verts[loop[1]], verts[loop[2]] ) > 0.0 )
	{
		tris.push_back( static_cast<unsigned>( loop[0] ) );
		tris.push_back( static_cast<unsigned>( loop[1] ) );
		tris.push_back( static_cast<unsigned>( loop[2] ) );
	}
	if ( tris.empty() ) return false;
	vertices.swap( verts );
	triangles.swap( tris );
	return true;
}

//! One building's roof lines made into one frame (26 Oct: on an ordinary roof they came out as loose pieces - "the result
//! not satisfied my taste - fix it"): the same line found twice, of whatever kind, is drawn once; an end that nearly
//! reaches another line or the building's outline (2 m short at most, or 1 m past it) is carried to it; an end within
//! 1.2 m of a corner of the outline goes to the corner; ends that come within a metre of each other meet at one point
//! (where their lines cross, when that is near); a piece under 3 m that touches nothing goes. 'fixedEnd' (2 a line:
//! first end, second end; may be empty) marks ends that stay where they are (the folds meeting at the top of a cone).
//! Returns the indices (into the lines as they were) of the lines kept, in order.
static std::vector<size_t> tidyRoofLines( std::vector<RoofLine>& lines, const Ring& outline, double m, const std::vector<unsigned char>& fixedEnd )
{
	const size_t n = lines.size();
	std::vector<unsigned char> drop( n, 0 );
	auto fixed = [&]( size_t i, int e ) { return fixedEnd.size() == 2 * n && fixedEnd[2 * i + static_cast<size_t>( e )]; };
	auto len2 = []( const RoofLine& L ) { return std::hypot( L.x1 - L.x0, L.y1 - L.y0 ); };
	auto endX = []( const RoofLine& L, int e ) { return e ? L.x1 : L.x0; };
	auto endY = []( const RoofLine& L, int e ) { return e ? L.y1 : L.y0; };
	auto endZ = []( const RoofLine& L, int e ) { return e ? L.z1 : L.z0; };
	// an end moved along its line or to a point: its height follows the line's slope
	auto moveEnd = []( RoofLine& L, int e, double x, double y, double z )
	{
		if ( e ) { L.x1 = x; L.y1 = y; L.z1 = z; }
		else     { L.x0 = x; L.y0 = y; L.z0 = z; }
	};
	auto heightAlong = [&]( const RoofLine& L, double x, double y )
	{
		const double l = len2( L );
		if ( l <= 0.0 ) return L.z0;
		const double t = ( ( x - L.x0 ) * ( L.x1 - L.x0 ) + ( y - L.y0 ) * ( L.y1 - L.y0 ) ) / ( l * l );
		return L.z0 + t * ( L.z1 - L.z0 );
	};
	auto segDist = []( double px, double py, double ax, double ay, double bx, double by )
	{
		const double vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
		double t = l2 > 0.0 ? ( ( px - ax ) * vx + ( py - ay ) * vy ) / l2 : 0.0;
		t = std::max( 0.0, std::min( 1.0, t ) );
		return std::hypot( px - ( ax + t * vx ), py - ( ay + t * vy ) );
	};
	const double sin5 = std::sin( 5.0 * 3.14159265358979323846 / 180.0 ), sin20 = std::sin( 20.0 * 3.14159265358979323846 / 180.0 );

	// ---- the same line twice (a ridge found as a fold and as a step, a step along a ridge): the longer stays
	for ( size_t i = 0; i < n; ++i )
	{
		for ( size_t j = 0; j < n; ++j )
		{
			if ( i == j || drop[i] || drop[j] ) continue;
			const RoofLine& A = lines[i];
			const RoofLine& B = lines[j];
			const double la = len2( A ), lb = len2( B );
			if ( la < lb || la <= 0.0 || lb <= 0.0 || ( la == lb && i > j ) ) continue;
			if ( std::fabs( ( A.x1 - A.x0 ) * ( B.y1 - B.y0 ) - ( A.y1 - A.y0 ) * ( B.x1 - B.x0 ) ) / ( la * lb ) > sin5 ) continue;
			// along most of the shorter, within 50 cm of the longer
			int near = 0;
			for ( int k = 0; k <= 4; ++k )
			{
				const double t = k / 4.0;
				if ( segDist( B.x0 + t * ( B.x1 - B.x0 ), B.y0 + t * ( B.y1 - B.y0 ), A.x0, A.y0, A.x1, A.y1 ) <= 0.5 * m ) ++near;
			}
			if ( near >= 4 ) drop[j] = 1;
		}
	}
	// ---- ends carried to the line or the outline edge they nearly reach
	for ( size_t i = 0; i < n; ++i )
	{
		if ( drop[i] ) continue;
		for ( int e = 0; e < 2; ++e )
		{
			if ( fixed( i, e ) ) continue;
			RoofLine& L = lines[i];
			const double l = len2( L );
			if ( l <= 0.0 ) continue;
			const double px = endX( L, e ), py = endY( L, e );
			const double ux = ( e ? 1.0 : -1.0 ) * ( L.x1 - L.x0 ) / l, uy = ( e ? 1.0 : -1.0 ) * ( L.y1 - L.y0 ) / l;
			double best = std::numeric_limits<double>::max();
			// where the ray from the end meets the segment a -> b (s within it), at t along the ray
			auto meet = [&]( double ax, double ay, double bx, double by, double tMin, double tMax, bool square )
			{
				const double vx = bx - ax, vy = by - ay, vl = std::hypot( vx, vy );
				if ( vl <= 0.0 ) return;
				const double den = ux * vy - uy * vx;
				if ( square && std::fabs( den ) / vl < sin20 ) return; // (along it: not a meeting)
				if ( std::fabs( den ) < 1e-12 ) return;
				const double wx = ax - px, wy = ay - py;
				const double t = ( wx * vy - wy * vx ) / den, s = ( wx * uy - wy * ux ) / den;
				if ( s < -0.02 || s > 1.02 || t < tMin || t > tMax ) return;
				if ( std::fabs( t ) < std::fabs( best ) ) best = t;
			};
			for ( size_t j = 0; j < n; ++j )
				if ( j != i && !drop[j] ) meet( lines[j].x0, lines[j].y0, lines[j].x1, lines[j].y1, -1.0 * m, 2.0 * m, true );
			for ( size_t k = 0; k < outline.size(); ++k )
			{
				const Point& a = outline[k];
				const Point& b = outline[( k + 1 ) % outline.size()];
				meet( a.x, a.y, b.x, b.y, -0.5 * m, 2.0 * m, true );
			}
			if ( best == std::numeric_limits<double>::max() || l + best < 0.5 * m ) continue;
			const double nx = px + ux * best, ny = py + uy * best;
			moveEnd( L, e, nx, ny, heightAlong( L, nx, ny ) );
		}
	}
	// ---- ends near a corner of the outline go to it
	for ( size_t i = 0; i < n; ++i )
	{
		if ( drop[i] ) continue;
		for ( int e = 0; e < 2; ++e )
		{
			if ( fixed( i, e ) ) continue;
			RoofLine& L = lines[i];
			double bestD = 1.2 * m;
			const Point* corner = nullptr;
			for ( const Point& c : outline )
			{
				const double d = std::hypot( c.x - endX( L, e ), c.y - endY( L, e ) );
				if ( d < bestD ) { bestD = d; corner = &c; }
			}
			if ( corner ) moveEnd( L, e, corner->x, corner->y, endZ( L, e ) );
		}
	}
	// ---- ends that come together meet at one point: where their lines cross, when that is near, else their middle
	{
		std::vector<int> parent( 2 * n );
		for ( size_t k = 0; k < 2 * n; ++k ) parent[k] = static_cast<int>( k );
		std::function<int( int )> root = [&]( int a ) { while ( parent[static_cast<size_t>( a )] != a ) a = parent[static_cast<size_t>( a )] = parent[static_cast<size_t>( parent[static_cast<size_t>( a )] )]; return a; };
		for ( size_t a = 0; a < 2 * n; ++a )
			for ( size_t b = a + 1; b < 2 * n; ++b )
			{
				if ( a / 2 == b / 2 || drop[a / 2] || drop[b / 2] ) continue;
				const RoofLine& A = lines[a / 2];
				const RoofLine& B = lines[b / 2];
				if ( std::hypot( endX( A, static_cast<int>( a % 2 ) ) - endX( B, static_cast<int>( b % 2 ) ), endY( A, static_cast<int>( a % 2 ) ) - endY( B, static_cast<int>( b % 2 ) ) ) <= 1.0 * m )
					parent[static_cast<size_t>( root( static_cast<int>( a ) ) )] = root( static_cast<int>( b ) );
			}
		std::map<int, std::vector<size_t>> groups;
		for ( size_t k = 0; k < 2 * n; ++k )
			if ( !drop[k / 2] ) groups[root( static_cast<int>( k ) )].push_back( k );
		for ( const auto& g : groups )
		{
			const std::vector<size_t>& ends = g.second;
			if ( ends.size() < 2 ) continue;
			double mx = 0.0, my = 0.0, mz = 0.0;
			bool anyFixed = false;
			double fx = 0.0, fy = 0.0;
			for ( size_t k : ends )
			{
				const RoofLine& L = lines[k / 2];
				const int e = static_cast<int>( k % 2 );
				mx += endX( L, e ); my += endY( L, e ); mz += endZ( L, e );
				if ( fixed( k / 2, e ) ) { anyFixed = true; fx = endX( L, e ); fy = endY( L, e ); }
			}
			mx /= ends.size(); my /= ends.size(); mz /= ends.size();
			double px = mx, py = my;
			bool onCorner = false;
			for ( const Point& c : outline )
				for ( size_t k : ends )
					if ( std::hypot( c.x - endX( lines[k / 2], static_cast<int>( k % 2 ) ), c.y - endY( lines[k / 2], static_cast<int>( k % 2 ) ) ) < 1e-6 ) { px = c.x; py = c.y; onCorner = true; }
			if ( anyFixed ) { px = fx; py = fy; }
			else if ( !onCorner )
			{
				// the point nearest all their lines
				double a11 = 0, a12 = 0, a22 = 0, b1 = 0, b2 = 0;
				for ( size_t k : ends )
				{
					const RoofLine& L = lines[k / 2];
					const double l = len2( L );
					if ( l <= 0.0 ) continue;
					const double nx = -( L.y1 - L.y0 ) / l, ny = ( L.x1 - L.x0 ) / l, c = nx * L.x0 + ny * L.y0;
					a11 += nx * nx; a12 += nx * ny; a22 += ny * ny; b1 += nx * c; b2 += ny * c;
				}
				const double det = a11 * a22 - a12 * a12;
				if ( det > 0.05 * std::max( 1e-12, a11 * a22 ) )
				{
					const double qx = ( b1 * a22 - b2 * a12 ) / det, qy = ( b2 * a11 - b1 * a12 ) / det;
					if ( std::hypot( qx - mx, qy - my ) <= 1.5 * m ) { px = qx; py = qy; }
				}
			}
			for ( size_t k : ends )
			{
				RoofLine& L = lines[k / 2];
				const int e = static_cast<int>( k % 2 );
				if ( fixed( k / 2, e ) ) continue;
				moveEnd( L, e, px, py, mz );
			}
		}
	}
	// ---- loose pieces: under 3 m and touching nothing (no other line or the outline within 30 cm of either end)
	for ( size_t i = 0; i < n; ++i )
	{
		if ( drop[i] ) continue;
		const RoofLine& L = lines[i];
		if ( len2( L ) < 0.5 * m ) { drop[i] = 1; continue; }
		if ( len2( L ) >= 3.0 * m ) continue;
		bool touches = false;
		for ( int e = 0; e < 2 && !touches; ++e )
		{
			const double px = endX( L, e ), py = endY( L, e );
			for ( size_t j = 0; j < n && !touches; ++j )
				if ( j != i && !drop[j] && segDist( px, py, lines[j].x0, lines[j].y0, lines[j].x1, lines[j].y1 ) <= 0.3 * m ) touches = true;
			for ( size_t k = 0; k < outline.size() && !touches; ++k )
			{
				const Point& a = outline[k];
				const Point& b = outline[( k + 1 ) % outline.size()];
				if ( segDist( px, py, a.x, a.y, b.x, b.y ) <= 0.3 * m ) touches = true;
			}
		}
		if ( !touches ) drop[i] = 1;
	}
	std::vector<size_t> kept;
	std::vector<RoofLine> out;
	for ( size_t i = 0; i < n; ++i )
	{
		if ( drop[i] ) continue;
		kept.push_back( i );
		out.push_back( lines[i] );
	}
	lines.swap( out );
	return kept;
}


//! The folds of a cone, tent or bell roof whose top is at (px, py), from the roof itself (26 Oct: on kch_cbd.1 the folds
//! found one by one gave 14 of the Sarawak assembly hall's 36 pleats and lines across them): the heights on rings round
//! the top, every half degree, each less its own average over 20 degrees; those rings added up show where the roof
//! rises (a ridge or a hip) and dips (a valley) at the same angle all the way down. Each such angle (8 or more, 3 degrees
//! apart at least) becomes a line from the top out to where its rise or dip stops (looked at against the roof half way to
//! the next folds either side, 3 cm or more). 'reach' bounds the rings. 'starts' gets how far from the top each fold was
//! seen to begin (the lantern and the spire hide the top). Returns false when the rings show no such pattern.
static bool coneFolds( const std::vector<float>& z, int W, int H, double x0, double y0, double cell, double m, double px, double py,
                       double reach, std::vector<RoofLine>& folds, std::vector<double>& starts, bool* regularOut = nullptr )
{
	folds.clear();
	starts.clear();
	if ( regularOut ) *regularOut = false;
	const double pi = 3.14159265358979323846;
	const int nA = 720; // half degrees
	auto zAt = [&]( double qx, double qy ) -> double
	{
		const int gx = static_cast<int>( std::floor( ( qx - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( qy - y0 ) / cell ) );
		if ( gx < 0 || gy < 0 || gx >= W || gy >= H ) return std::numeric_limits<double>::quiet_NaN();
		return z[static_cast<size_t>( gy ) * W + gx];
	};
	auto ringAt = [&]( double r, std::vector<double>& v ) -> bool
	{
		v.assign( nA, std::numeric_limits<double>::quiet_NaN() );
		int valid = 0;
		for ( int a = 0; a < nA; ++a )
		{
			const double t = a * 2.0 * pi / nA;
			v[static_cast<size_t>( a )] = zAt( px + r * std::cos( t ), py + r * std::sin( t ) );
			valid += std::isnan( v[static_cast<size_t>( a )] ) ? 0 : 1;
		}
		if ( valid < 0.8 * nA ) return false;
		// gaps from the nearest values either side
		for ( int a = 0; a < nA; ++a )
		{
			if ( !std::isnan( v[static_cast<size_t>( a )] ) ) continue;
			for ( int d = 1; d < nA / 2; ++d )
			{
				const double l = v[static_cast<size_t>( ( a - d + nA ) % nA )], rr = v[static_cast<size_t>( ( a + d ) % nA )];
				if ( !std::isnan( l ) || !std::isnan( rr ) ) { v[static_cast<size_t>( a )] = std::isnan( l ) ? rr : std::isnan( rr ) ? l : 0.5 * ( l + rr ); break; }
			}
		}
		return true;
	};
	const double r0 = std::max( 2.0 * m, 0.25 * reach ), r1 = 0.95 * reach;
	// the top where the pattern comes out sharpest: a centre a metre off smears the folds across the rings (kch_cbd.1's
	// folds, found one by one, met 1 to 2 m from the hall's real top). Rings every 2 m, every degree, tried within 3 m,
	// then within half a metre
	{
		auto sharpness = [&]( double cx, double cy )
		{
			std::vector<double> s( 360, 0.0 ), ring( 360 );
			int k = 0;
			for ( double r = r0; r <= r1; r += 2.0 * m )
			{
				int valid = 0;
				for ( int a = 0; a < 360; ++a )
				{
					const double t = a * pi / 180.0;
					ring[static_cast<size_t>( a )] = zAt( cx + r * std::cos( t ), cy + r * std::sin( t ) );
					valid += std::isnan( ring[static_cast<size_t>( a )] ) ? 0 : 1;
				}
				if ( valid < 300 ) continue;
				double mean = 0.0;
				int c = 0;
				for ( double x : ring ) if ( !std::isnan( x ) ) { mean += x; ++c; }
				mean /= c;
				for ( int a = 0; a < 360; ++a )
				{
					// against its neighbours 5 degrees either side
					const double l = ring[static_cast<size_t>( ( a + 355 ) % 360 )], rr = ring[static_cast<size_t>( ( a + 5 ) % 360 )], x = ring[static_cast<size_t>( a )];
					if ( !std::isnan( l ) && !std::isnan( rr ) && !std::isnan( x ) ) s[static_cast<size_t>( a )] += x - 0.5 * ( l + rr );
				}
				++k;
			}
			if ( k == 0 ) return 0.0;
			double e = 0.0;
			for ( double x : s ) e += ( x / k ) * ( x / k );
			return e;
		};
		double best = sharpness( px, py ), bx = px, by = py;
		for ( double step : { 0.5 * m, 0.1 * m } )
		{
			const double span = step > 0.2 * m ? 3.0 * m : 0.5 * m;
			const double cx0 = bx, cy0 = by;
			for ( double dy = -span; dy <= span + 1e-9; dy += step )
				for ( double dx = -span; dx <= span + 1e-9; dx += step )
				{
					const double e = sharpness( cx0 + dx, cy0 + dy );
					if ( e > best ) { best = e; bx = cx0 + dx; by = cy0 + dy; }
				}
		}
		if ( std::getenv( "LCM_ROOF_DEBUG" ) ) std::fprintf( stderr, "CONE top moved %.2f m\n", std::hypot( bx - px, by - py ) / m );
		px = bx;
		py = by;
	}
	// each ring less its own average over 20 degrees, scaled by its spread, added up
	std::vector<double> sum( nA, 0.0 );
	int rings = 0;
	std::vector<double> v, res( nA );
	for ( double r = r0; r <= r1; r += std::max( 0.5 * m, cell ) )
	{
		if ( !ringAt( r, v ) ) continue;
		const int w = 20; // 10 degrees either side
		double s = 0.0;
		for ( int a = -w; a <= w; ++a ) s += v[static_cast<size_t>( ( a + nA ) % nA )];
		for ( int a = 0; a < nA; ++a )
		{
			res[static_cast<size_t>( a )] = v[static_cast<size_t>( a )] - s / ( 2 * w + 1 );
			s += v[static_cast<size_t>( ( a + w + 1 ) % nA )] - v[static_cast<size_t>( ( a - w + nA ) % nA )];
		}
		std::vector<double> absr( nA );
		for ( int a = 0; a < nA; ++a ) absr[static_cast<size_t>( a )] = std::fabs( res[static_cast<size_t>( a )] );
		std::nth_element( absr.begin(), absr.begin() + nA / 2, absr.end() );
		const double spread = std::max( 0.01 * m, absr[nA / 2] );
		for ( int a = 0; a < nA; ++a ) sum[static_cast<size_t>( a )] += res[static_cast<size_t>( a )] / spread;
		++rings;
	}
	if ( std::getenv( "LCM_ROOF_DEBUG" ) ) std::fprintf( stderr, "CONE reach %.1f m, %d rings from %.1f to %.1f m\n", reach / m, rings, r0 / m, r1 / m );
	if ( rings < 4 ) return false;
	for ( double& s : sum ) s /= rings;
	// the folds: the highest and the lowest within 3 degrees either side, standing out (a third of the typical spread)
	std::vector<std::pair<int, int>> peaks; // (angle, +1 ridge / -1 valley)
	for ( int a = 0; a < nA; ++a )
	{
		const double s = sum[static_cast<size_t>( a )];
		if ( std::fabs( s ) < 0.35 ) continue;
		bool best = true;
		for ( int d = -6; d <= 6 && best; ++d )
		{
			if ( d == 0 ) continue;
			const double o = sum[static_cast<size_t>( ( a + d + nA ) % nA )];
			best = s > 0 ? ( o < s || ( o == s && d > 0 ) ) : ( o > s || ( o == s && d > 0 ) );
		}
		if ( best ) peaks.push_back( { a, s > 0 ? 1 : -1 } );
	}
	if ( peaks.size() < 8 ) return false;
	// a pleated roof is regular: when the ridges found sit on an even pattern (N of them round the roof, half of them found
	// or more, all within a few degrees of it), the pattern is drawn whole - its valleys half way between - and a fold that
	// cannot be followed on the scan takes the typical length of the others (kch_cbd.1's scan of the assembly hall showed
	// 27 of its 36 pleats)
	bool regular = false;
	{
		std::vector<double> ridges;
		for ( const auto& p : peaks ) if ( p.second > 0 ) ridges.push_back( p.first * 2.0 * pi / nA );
		int bestN = 0;
		double bestR = 0.0, bestPhase = 0.0;
		for ( int N = 4; N <= 60; ++N )
		{
			if ( ridges.size() < 0.5 * N || ridges.size() > 1.2 * N ) continue;
			double cs = 0.0, sn = 0.0;
			for ( double t : ridges ) { cs += std::cos( N * t ); sn += std::sin( N * t ); }
			const double R = std::hypot( cs, sn ) / ridges.size();
			if ( R > bestR ) { bestR = R; bestN = N; bestPhase = std::atan2( sn, cs ) / N; }
		}
		if ( std::getenv( "LCM_ROOF_DEBUG" ) ) std::fprintf( stderr, "CONE %zu ridges: best %d round it, %.2f in step\n", ridges.size(), bestN, bestR );
		if ( bestN >= 4 && bestR >= 0.9 )
		{
			std::vector<std::pair<int, int>> full;
			for ( int j = 0; j < bestN; ++j )
			{
				const double tr = bestPhase + 2.0 * pi * j / bestN, tv = tr + pi / bestN;
				full.push_back( { static_cast<int>( std::lround( tr / ( 2.0 * pi ) * nA ) % nA + nA ) % nA, 1 } );
				full.push_back( { static_cast<int>( std::lround( tv / ( 2.0 * pi ) * nA ) % nA + nA ) % nA, -1 } );
			}
			std::sort( full.begin(), full.end() );
			peaks.swap( full );
			regular = true;
			if ( regularOut ) *regularOut = true;
		}
	}
	std::vector<double> firsts, lasts;
	std::vector<int> failed;
	// each fold followed out from the top: its rise (or dip) against the roof half way to the folds either side
	for ( size_t k = 0; k < peaks.size(); ++k )
	{
		const int a = peaks[k].first, sgn = peaks[k].second;
		const int prev = peaks[( k + peaks.size() - 1 ) % peaks.size()].first, next = peaks[( k + 1 ) % peaks.size()].first;
		const int dl = std::max( 4, ( ( a - prev + nA ) % nA ) / 2 ), dr = std::max( 4, ( ( next - a + nA ) % nA ) / 2 );
		const double t = a * 2.0 * pi / nA, tl = ( a - dl ) * 2.0 * pi / nA, tr = ( a + dr ) * 2.0 * pi / nA;
		double first = -1.0, last = -1.0, lastSeen = -1.0;
		int run = 0;
		for ( double r = 1.0 * m; r <= 1.05 * reach; r += 0.5 * m )
		{
			const double zc = zAt( px + r * std::cos( t ), py + r * std::sin( t ) );
			const double zl = zAt( px + r * std::cos( tl ), py + r * std::sin( tl ) ), zr = zAt( px + r * std::cos( tr ), py + r * std::sin( tr ) );
			if ( std::isnan( zc ) || std::isnan( zl ) || std::isnan( zr ) ) { if ( lastSeen >= 0.0 && r - lastSeen > 1.5 * m ) break; continue; }
			const bool shows = sgn * ( zc - 0.5 * ( zl + zr ) ) >= 0.03 * m;
			if ( shows )
			{
				++run;
				if ( run >= 3 && first < 0.0 ) first = r - 1.0 * m;
				lastSeen = r;
				if ( first >= 0.0 ) last = r;
			}
			else
			{
				run = 0;
				if ( first >= 0.0 && r - lastSeen > 1.5 * m ) break;
			}
		}
		if ( first < 0.0 || last - first < 3.0 * m ) { failed.push_back( static_cast<int>( k ) ); continue; }
		RoofLine L;
		L.kind = sgn > 0 ? RoofLine::Ridge : RoofLine::Valley;
		L.x0 = px; L.y0 = py;
		L.x1 = px + last * std::cos( t ); L.y1 = py + last * std::sin( t );
		L.z0 = L.z1 = 0.0;
		folds.push_back( L );
		starts.push_back( first );
		firsts.push_back( first );
		lasts.push_back( last );
	}
	if ( regular && !lasts.empty() && failed.size() < peaks.size() / 2 )
	{
		std::sort( firsts.begin(), firsts.end() );
		std::sort( lasts.begin(), lasts.end() );
		const double first = firsts[firsts.size() / 2], last = lasts[lasts.size() / 2];
		for ( int k : failed )
		{
			const double t = peaks[static_cast<size_t>( k )].first * 2.0 * pi / nA;
			RoofLine L;
			L.kind = peaks[static_cast<size_t>( k )].second > 0 ? RoofLine::Ridge : RoofLine::Valley;
			L.x0 = px; L.y0 = py;
			L.x1 = px + last * std::cos( t ); L.y1 = py + last * std::sin( t );
			L.z0 = L.z1 = 0.0;
			folds.push_back( L );
			starts.push_back( first );
		}
	}
	if ( std::getenv( "LCM_ROOF_DEBUG" ) ) std::fprintf( stderr, "CONE %zu peaks%s, %zu folds (%zu not followed)\n", peaks.size(), regular ? " (regular)" : "", folds.size(), failed.size() );
	return folds.size() >= 8;
}

//! A roof as planes and the lines where they meet - drawn like a roof plan (26 Oct: the folds of kch_cbd_1's roofs came
//! out as loose pieces, "the result not satisfied my taste - fix it"). The height grid ('z', NaN where empty; cell
//! centres at x0 + (i + 0.5) cell) is cut into planes: grown from the smoothest cells, neighbours that are one plane
//! merged, then every roof cell given to the plane it lies on, or the nearest. Where three planes or more meet, or two and
//! the outline, is a node of the plan - where the planes meet, or the outline's corner. Two planes meeting along a fold
//! get one straight line from node to node (a ridge, a hip or a valley); two meeting at a jump in height, the border
//! between them at the top of the higher (a step). Returns false (and nothing) when the roof is not made of planes: under
//! 70 % of it within 25 cm of one, 45 % or more of its folds (by length) rounded - a curved roof cut into facets - or
//! more than 400 planes.
static bool roofPlan( const std::vector<float>& z, const std::vector<unsigned char>& inside, int W, int H, double x0, double y0, double cell,
                      double m, const Ring& outline, std::vector<RoofLine>& out )
{
	out.clear();
	const double pi = 3.14159265358979323846;
	const size_t n = static_cast<size_t>( W ) * H;
	auto X = [&]( size_t i ) { return x0 + ( static_cast<double>( i % W ) + 0.5 ) * cell; };
	auto Y = [&]( size_t i ) { return y0 + ( static_cast<double>( i / W ) + 0.5 ) * cell; };
	auto has = [&]( size_t i ) { return inside[i] && !std::isnan( z[i] ); };
	size_t roofCells = 0;
	for ( size_t i = 0; i < n; ++i ) roofCells += has( i ) ? 1 : 0;
	if ( roofCells < 50 || outline.size() < 3 ) return false;
	struct Plane { double a = 0.0, b = 0.0, c = 0.0, rms = 1e30; }; // z = a x + b y + c
	auto at = []( const Plane& p, double x, double y ) { return p.a * x + p.b * y + p.c; };
	auto fit = [&]( const std::vector<size_t>& cells, Plane& p ) -> bool
	{
		if ( cells.size() < 6 ) return false;
		double mx = 0, my = 0, mz = 0;
		for ( size_t i : cells ) { mx += X( i ); my += Y( i ); mz += z[i]; }
		const double k = static_cast<double>( cells.size() );
		mx /= k; my /= k; mz /= k;
		double sxx = 0, sxy = 0, syy = 0, sxz = 0, syz = 0;
		for ( size_t i : cells )
		{
			const double dx = X( i ) - mx, dy = Y( i ) - my, dz = z[i] - mz;
			sxx += dx * dx; sxy += dx * dy; syy += dy * dy; sxz += dx * dz; syz += dy * dz;
		}
		const double det = sxx * syy - sxy * sxy;
		if ( std::fabs( det ) < 1e-12 ) return false;
		p.a = ( sxz * syy - syz * sxy ) / det;
		p.b = ( syz * sxx - sxz * sxy ) / det;
		p.c = mz - p.a * mx - p.b * my;
		double r = 0.0;
		for ( size_t i : cells ) { const double e = z[i] - at( p, X( i ), Y( i ) ); r += e * e; }
		p.rms = std::sqrt( r / k );
		return true;
	};
	auto cosBetween = []( const Plane& p, const Plane& q )
	{
		return ( p.a * q.a + p.b * q.b + 1.0 ) / std::sqrt( ( p.a * p.a + p.b * p.b + 1.0 ) * ( q.a * q.a + q.b * q.b + 1.0 ) );
	};
	auto findRoot = []( std::vector<int>& parent, int a )
	{
		while ( parent[static_cast<size_t>( a )] != a ) a = parent[static_cast<size_t>( a )] = parent[static_cast<size_t>( parent[static_cast<size_t>( a )] )];
		return a;
	};

	// ---- the plane round each cell (half a metre)
	const int rl = std::max( 1, static_cast<int>( std::lround( 0.5 * m / cell ) ) );
	std::vector<Plane> local( n );
	{
		std::vector<size_t> nb;
		const size_t full = static_cast<size_t>( ( 2 * rl + 1 ) * ( 2 * rl + 1 ) );
		for ( size_t i = 0; i < n; ++i )
		{
			if ( !has( i ) ) continue;
			const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
			nb.clear();
			for ( int dy = -rl; dy <= rl; ++dy )
				for ( int dx = -rl; dx <= rl; ++dx )
				{
					const int xx = x + dx, yy = y + dy;
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const size_t j = static_cast<size_t>( yy ) * W + xx;
					if ( has( j ) ) nb.push_back( j );
				}
			if ( nb.size() * 10 >= full * 7 ) fit( nb, local[i] );
		}
	}
	// ---- planes grown from the smoothest cells: a neighbour joins when it lies on the plane (12 cm) and, where its own
	// neighbourhood is smooth, faces the same way (12 degrees); planes of 2 m2 or more
	std::vector<int> label( n, -1 );
	std::vector<Plane> planes;
	{
		std::vector<size_t> order;
		for ( size_t i = 0; i < n; ++i ) if ( has( i ) && local[i].rms <= 0.05 * m ) order.push_back( i );
		std::sort( order.begin(), order.end(), [&]( size_t a, size_t b ) { return local[a].rms < local[b].rms; } );
		const double onPlane = 0.12 * m, cosTurn = std::cos( 12.0 * pi / 180.0 );
		const size_t minCells = static_cast<size_t>( std::ceil( 2.0 * m * m / ( cell * cell ) ) );
		std::vector<unsigned char> tried( n, 0 );
		std::vector<size_t> members, stack;
		for ( size_t seed : order )
		{
			if ( label[seed] >= 0 || tried[seed] ) continue;
			Plane plane = local[seed];
			const int id = static_cast<int>( planes.size() );
			members.assign( 1, seed );
			label[seed] = id;
			stack.assign( 1, seed );
			size_t refitAt = 16;
			while ( !stack.empty() )
			{
				const size_t i = stack.back();
				stack.pop_back();
				const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
				const int dxs[4] = { 1, -1, 0, 0 }, dys[4] = { 0, 0, 1, -1 };
				for ( int q = 0; q < 4; ++q )
				{
					const int xx = x + dxs[q], yy = y + dys[q];
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const size_t j = static_cast<size_t>( yy ) * W + xx;
					if ( label[j] >= 0 || !has( j ) ) continue;
					if ( std::fabs( z[j] - at( plane, X( j ), Y( j ) ) ) > onPlane ) continue;
					if ( local[j].rms <= 0.08 * m && cosBetween( local[j], plane ) < cosTurn ) continue;
					label[j] = id;
					members.push_back( j );
					stack.push_back( j );
				}
				if ( members.size() >= refitAt )
				{
					Plane f;
					if ( fit( members, f ) ) plane = f;
					refitAt = members.size() * 2;
				}
			}
			Plane f;
			// (not steeper than 55 degrees: the side of a rooftop box, a parapet, a wall seen at the roof's edge)
			if ( members.size() >= minCells && fit( members, f ) && f.rms <= 0.08 * m && std::hypot( f.a, f.b ) <= std::tan( 55.0 * pi / 180.0 ) )
				planes.push_back( f );
			else
				for ( size_t i : members ) { label[i] = -1; tried[i] = 1; }
		}
	}
	if ( planes.empty() ) return false;
	// relabels the cells through 'to' (-1: none), compacts the ids and refits every plane on its cells
	auto renumber = [&]( std::vector<int> to )
	{
		std::vector<int> compact( to.size(), -1 );
		int k = 0;
		for ( size_t p = 0; p < to.size(); ++p )
			if ( to[p] == static_cast<int>( p ) ) compact[p] = k++;
		for ( size_t i = 0; i < n; ++i )
			if ( label[i] >= 0 ) label[i] = to[static_cast<size_t>( label[i] )] >= 0 ? compact[static_cast<size_t>( to[static_cast<size_t>( label[i] )] )] : -1;
		std::vector<std::vector<size_t>> cellsOf( static_cast<size_t>( k ) );
		for ( size_t i = 0; i < n; ++i ) if ( label[i] >= 0 && has( i ) ) cellsOf[static_cast<size_t>( label[i] )].push_back( i );
		std::vector<Plane> next( static_cast<size_t>( k ) );
		for ( size_t p = 0; p < next.size(); ++p )
		{
			// (from the cells near the old plane: a rough cell given to it does not tilt it)
			std::vector<size_t> good;
			if ( p < planes.size() )
				for ( size_t i : cellsOf[p] ) if ( std::fabs( z[i] - at( planes[p], X( i ), Y( i ) ) ) <= 0.25 * m ) good.push_back( i );
			if ( !fit( good.size() >= 6 ? good : cellsOf[p], next[p] ) && p < planes.size() ) next[p] = planes[p];
		}
		planes.swap( next );
	};
	// border cells of each pair of neighbouring planes (the cell of either, the one to its right or above)
	auto borders = [&]()
	{
		std::map<std::pair<int, int>, std::vector<size_t>> b;
		for ( size_t i = 0; i < n; ++i )
		{
			const int p = label[i];
			if ( p < 0 ) continue;
			const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
			if ( x + 1 < W && label[i + 1] >= 0 && label[i + 1] != p ) b[{ std::min( p, label[i + 1] ), std::max( p, label[i + 1] ) }].push_back( i );
			if ( y + 1 < H && label[i + W] >= 0 && label[i + W] != p ) b[{ std::min( p, label[i + W] ), std::max( p, label[i + W] ) }].push_back( i );
		}
		return b;
	};
	// ---- neighbours that are one plane, split by noise: within 10 degrees, and one plane fits both about as well (8 cm,
	// and no more than 2 cm worse than the rougher of the two) - a drone scan's flat roof waves by 10 to 20 cm and came out
	// as 31 planes (kch_cbd_1's 2,900 m2 block); a low-pitched roof's two sides (5 degrees each) fit one plane 10 cm worse
	for ( int round = 0; round < 6; ++round )
	{
		const auto b = borders();
		std::vector<std::vector<size_t>> cellsOf( planes.size() );
		for ( size_t i = 0; i < n; ++i ) if ( label[i] >= 0 && has( i ) ) cellsOf[static_cast<size_t>( label[i] )].push_back( i );
		std::vector<std::pair<double, std::pair<int, int>>> pairs;
		const double cos10 = std::cos( 10.0 * pi / 180.0 );
		for ( const auto& kv : b )
		{
			if ( kv.second.size() < 4 ) continue;
			const double c = cosBetween( planes[static_cast<size_t>( kv.first.first )], planes[static_cast<size_t>( kv.first.second )] );
			if ( c >= cos10 ) pairs.push_back( { -c, kv.first } );
		}
		std::sort( pairs.begin(), pairs.end() ); // the most alike first
		std::vector<int> to( planes.size() );
		for ( size_t p = 0; p < to.size(); ++p ) to[p] = static_cast<int>( p );
		std::vector<unsigned char> taken( planes.size(), 0 );
		bool merged = false;
		for ( const auto& pr : pairs )
		{
			const int p = pr.second.first, q = pr.second.second;
			if ( taken[static_cast<size_t>( p )] || taken[static_cast<size_t>( q )] ) continue;
			std::vector<size_t> both = cellsOf[static_cast<size_t>( p )];
			both.insert( both.end(), cellsOf[static_cast<size_t>( q )].begin(), cellsOf[static_cast<size_t>( q )].end() );
			Plane f;
			if ( !fit( both, f ) ) continue;
			const double worse = std::max( planes[static_cast<size_t>( p )].rms, planes[static_cast<size_t>( q )].rms );
			if ( f.rms > 0.08 * m || f.rms > worse + 0.02 * m ) continue;
			to[static_cast<size_t>( q )] = p;
			taken[static_cast<size_t>( p )] = taken[static_cast<size_t>( q )] = 1;
			merged = true;
		}
		if ( !merged ) break;
		renumber( to );
	}
	// ---- every roof cell to a plane: the neighbours' plane it lies on (25 cm), spreading out; then the rest - rough
	// cells, a chimney, a gap in the scan - to the plane next to it
	size_t covered = 0;
	{
		for ( int pass = 0; pass < 200; ++pass )
		{
			std::vector<int> next = label;
			bool changed = false;
			for ( size_t i = 0; i < n; ++i )
			{
				if ( label[i] >= 0 || !has( i ) ) continue;
				const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
				const size_t nb[4] = { i - 1, i + 1, i - W, i + W };
				const bool ok[4] = { x > 0, x + 1 < W, y > 0, y + 1 < H };
				double best = 0.25 * m;
				for ( int q = 0; q < 4; ++q )
				{
					if ( !ok[q] || label[nb[q]] < 0 ) continue;
					const double e = std::fabs( z[i] - at( planes[static_cast<size_t>( label[nb[q]] )], X( i ), Y( i ) ) );
					if ( e <= best ) { best = e; next[i] = label[nb[q]]; changed = true; }
				}
			}
			label.swap( next );
			if ( !changed ) break;
		}
		for ( size_t i = 0; i < n; ++i ) covered += ( label[i] >= 0 && has( i ) ) ? 1 : 0;
		for ( int pass = 0; pass < W + H; ++pass )
		{
			std::vector<int> next = label;
			bool changed = false;
			for ( size_t i = 0; i < n; ++i )
			{
				if ( label[i] >= 0 || !inside[i] ) continue;
				const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
				const size_t nb[4] = { i - 1, i + 1, i - W, i + W };
				const bool ok[4] = { x > 0, x + 1 < W, y > 0, y + 1 < H };
				double best = std::numeric_limits<double>::max();
				for ( int q = 0; q < 4; ++q )
				{
					if ( !ok[q] || label[nb[q]] < 0 ) continue;
					const double e = has( i ) ? std::fabs( z[i] - at( planes[static_cast<size_t>( label[nb[q]] )], X( i ), Y( i ) ) ) : 0.0;
					if ( e < best ) { best = e; next[i] = label[nb[q]]; changed = true; }
				}
			}
			label.swap( next );
			if ( !changed ) break;
		}
	}
	const bool planDebug = std::getenv( "LCM_ROOF_DEBUG" ) != nullptr;
	if ( planDebug ) std::fprintf( stderr, "PLAN %zu roof cells, %zu planes, %.2f covered\n", roofCells, planes.size(), static_cast<double>( covered ) / roofCells );
	if ( covered < 0.7 * roofCells ) return false;
	// ---- planes under 3 m2 go to the neighbour they share the longest border with; ragged borders smoothed
	for ( int round = 0; round < 3; ++round )
	{
		std::vector<size_t> area( planes.size(), 0 );
		for ( size_t i = 0; i < n; ++i ) if ( label[i] >= 0 ) ++area[static_cast<size_t>( label[i] )];
		const auto b = borders();
		std::vector<int> to( planes.size() );
		for ( size_t p = 0; p < to.size(); ++p ) to[p] = static_cast<int>( p );
		std::vector<size_t> longest( planes.size(), 0 );
		bool any = false;
		for ( const auto& kv : b )
			for ( int side = 0; side < 2; ++side )
			{
				const int p = side ? kv.first.second : kv.first.first, q = side ? kv.first.first : kv.first.second;
				if ( area[static_cast<size_t>( p )] * cell * cell >= 3.0 * m * m || area[static_cast<size_t>( q )] < area[static_cast<size_t>( p )] ) continue;
				if ( kv.second.size() > longest[static_cast<size_t>( p )] ) { longest[static_cast<size_t>( p )] = kv.second.size(); to[static_cast<size_t>( p )] = q; any = true; }
			}
		if ( !any ) break;
		// (a plane given to one that is itself given away follows it)
		for ( size_t p = 0; p < to.size(); ++p )
			for ( int guard = 0; guard < 10 && to[static_cast<size_t>( to[p] )] != to[p]; ++guard ) to[p] = to[static_cast<size_t>( to[p] )];
		renumber( to );
	}
	for ( int pass = 0; pass < 2; ++pass )
	{
		std::vector<int> next = label;
		for ( int y = 1; y + 1 < H; ++y )
			for ( int x = 1; x + 1 < W; ++x )
			{
				const size_t i = static_cast<size_t>( y ) * W + x;
				if ( label[i] < 0 ) continue;
				std::map<int, int> votes;
				for ( int dy = -1; dy <= 1; ++dy )
					for ( int dx = -1; dx <= 1; ++dx ) ++votes[label[i + static_cast<size_t>( dy ) * W + dx]];
				for ( const auto& v : votes )
					if ( v.first >= 0 && v.first != label[i] && v.second >= 6 ) next[i] = v.first;
			}
		label.swap( next );
	}
	if ( planDebug ) std::fprintf( stderr, "PLAN after merging: %zu planes\n", planes.size() );
	if ( planes.size() > 400 ) return false;

	// ---- the nodes: grid corners with three labels round them or more (the outside counts as one), within 80 cm of
	// each other one node
	auto lab = [&]( int x, int y ) { return ( x < 0 || y < 0 || x >= W || y >= H ) ? -1 : ( inside[static_cast<size_t>( y ) * W + x] ? label[static_cast<size_t>( y ) * W + x] : -1 ); };
	struct Junction { double x, y; std::vector<int> labels; };
	std::vector<Junction> js;
	for ( int vy = 0; vy <= H; ++vy )
		for ( int vx = 0; vx <= W; ++vx )
		{
			const int l[4] = { lab( vx - 1, vy - 1 ), lab( vx, vy - 1 ), lab( vx - 1, vy ), lab( vx, vy ) };
			std::vector<int> s( l, l + 4 );
			std::sort( s.begin(), s.end() );
			s.erase( std::unique( s.begin(), s.end() ), s.end() );
			if ( s.size() >= 3 ) js.push_back( { x0 + vx * cell, y0 + vy * cell, s } );
		}
	if ( js.size() > 20000 ) return false;
	struct Node { double x = 0.0, y = 0.0; std::vector<int> labels; bool outside = false; };
	std::vector<Node> nodes;
	{
		std::vector<int> parent( js.size() );
		for ( size_t k = 0; k < js.size(); ++k ) parent[k] = static_cast<int>( k );
		for ( size_t a = 0; a < js.size(); ++a )
			for ( size_t b = a + 1; b < js.size(); ++b )
				if ( std::hypot( js[a].x - js[b].x, js[a].y - js[b].y ) <= 0.8 * m ) parent[static_cast<size_t>( findRoot( parent, static_cast<int>( a ) ) )] = findRoot( parent, static_cast<int>( b ) );
		std::map<int, size_t> nodeOf;
		std::vector<int> count;
		for ( size_t k = 0; k < js.size(); ++k )
		{
			const int r = findRoot( parent, static_cast<int>( k ) );
			if ( !nodeOf.count( r ) ) { nodeOf[r] = nodes.size(); nodes.push_back( Node() ); count.push_back( 0 ); }
			Node& N = nodes[nodeOf[r]];
			N.x += js[k].x; N.y += js[k].y; ++count[nodeOf[r]];
			for ( int l : js[k].labels ) N.labels.push_back( l );
		}
		for ( size_t k = 0; k < nodes.size(); ++k )
		{
			Node& N = nodes[k];
			N.x /= count[k]; N.y /= count[k];
			std::sort( N.labels.begin(), N.labels.end() );
			N.labels.erase( std::unique( N.labels.begin(), N.labels.end() ), N.labels.end() );
			N.outside = !N.labels.empty() && N.labels.front() < 0;
		}
	}
	// where each node is: on the outline (its corner, within 1.5 m), or where its planes meet - the planes whose heights
	// there agree (within 40 cm: a step's lower plane is not one of them)
	auto onOutline = [&]( double& px, double& py )
	{
		double bestC = 1.5 * m;
		const Point* corner = nullptr;
		for ( const Point& c : outline )
		{
			const double d = std::hypot( c.x - px, c.y - py );
			if ( d < bestC ) { bestC = d; corner = &c; }
		}
		if ( corner ) { px = corner->x; py = corner->y; return; }
		double best = std::numeric_limits<double>::max(), bx = px, by = py;
		for ( size_t k = 0; k < outline.size(); ++k )
		{
			const Point& a = outline[k];
			const Point& b = outline[( k + 1 ) % outline.size()];
			const double vx = b.x - a.x, vy = b.y - a.y, l2 = vx * vx + vy * vy;
			const double t = l2 > 0.0 ? std::max( 0.0, std::min( 1.0, ( ( px - a.x ) * vx + ( py - a.y ) * vy ) / l2 ) ) : 0.0;
			const double qx = a.x + t * vx, qy = a.y + t * vy, d = std::hypot( qx - px, qy - py );
			if ( d < best ) { best = d; bx = qx; by = qy; }
		}
		if ( best <= 1.0 * m ) { px = bx; py = by; }
	};
	for ( Node& N : nodes )
	{
		if ( N.outside ) { onOutline( N.x, N.y ); continue; }
		std::vector<std::pair<double, int>> hs;
		for ( int l : N.labels ) if ( l >= 0 ) hs.push_back( { at( planes[static_cast<size_t>( l )], N.x, N.y ), l } );
		std::sort( hs.begin(), hs.end() );
		std::vector<int> group, best;
		for ( size_t k = 0; k < hs.size(); ++k )
		{
			if ( k > 0 && hs[k].first - hs[k - 1].first > 0.4 * m ) group.clear();
			group.push_back( hs[k].second );
			if ( group.size() > best.size() ) best = group;
		}
		if ( best.size() >= 3 )
		{
			// the point nearest all of them: a x + b y - z = -c, least squares
			double M[3][3] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } }, v[3] = { 0, 0, 0 };
			for ( int l : best )
			{
				const Plane& P = planes[static_cast<size_t>( l )];
				const double r[3] = { P.a, P.b, -1.0 };
				for ( int a = 0; a < 3; ++a )
				{
					for ( int b = 0; b < 3; ++b ) M[a][b] += r[a] * r[b];
					v[a] += r[a] * -P.c;
				}
			}
			const double det = M[0][0] * ( M[1][1] * M[2][2] - M[1][2] * M[2][1] ) - M[0][1] * ( M[1][0] * M[2][2] - M[1][2] * M[2][0] )
			                 + M[0][2] * ( M[1][0] * M[2][1] - M[1][1] * M[2][0] );
			if ( std::fabs( det ) > 1e-12 )
			{
				const double sx = ( v[0] * ( M[1][1] * M[2][2] - M[1][2] * M[2][1] ) - M[0][1] * ( v[1] * M[2][2] - M[1][2] * v[2] ) + M[0][2] * ( v[1] * M[2][1] - M[1][1] * v[2] ) ) / det;
				const double sy = ( M[0][0] * ( v[1] * M[2][2] - M[1][2] * v[2] ) - v[0] * ( M[1][0] * M[2][2] - M[1][2] * M[2][0] ) + M[0][2] * ( M[1][0] * v[2] - v[1] * M[2][0] ) ) / det;
				if ( std::hypot( sx - N.x, sy - N.y ) <= 1.2 * m ) { N.x = sx; N.y = sy; }
			}
		}
		else if ( best.size() == 2 )
		{
			// on the line where the two meet
			const Plane& A = planes[static_cast<size_t>( best[0] )];
			const Plane& B = planes[static_cast<size_t>( best[1] )];
			const double da = A.a - B.a, db = A.b - B.b, dc = A.c - B.c, l2 = da * da + db * db;
			if ( l2 > 1e-12 )
			{
				const double off = ( da * N.x + db * N.y + dc ) / l2;
				if ( std::fabs( off ) * std::sqrt( l2 ) <= 1.0 * m ) { N.x -= da * off; N.y -= db * off; }
			}
		}
	}

	// ---- the lines: each stretch of border between two planes
	std::vector<double> cxOf( planes.size(), 0.0 ), cyOf( planes.size(), 0.0 );
	{
		std::vector<size_t> k( planes.size(), 0 );
		for ( size_t i = 0; i < n; ++i )
			if ( label[i] >= 0 ) { cxOf[static_cast<size_t>( label[i] )] += X( i ); cyOf[static_cast<size_t>( label[i] )] += Y( i ); ++k[static_cast<size_t>( label[i] )]; }
		for ( size_t p = 0; p < planes.size(); ++p ) if ( k[p] ) { cxOf[p] /= k[p]; cyOf[p] /= k[p]; }
	}
	std::map<std::pair<int, int>, std::vector<std::pair<double, double>>> samples;
	for ( size_t i = 0; i < n; ++i )
	{
		const int p = label[i];
		if ( p < 0 || !inside[i] ) continue;
		const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
		if ( x + 1 < W && inside[i + 1] && label[i + 1] >= 0 && label[i + 1] != p )
			samples[{ std::min( p, label[i + 1] ), std::max( p, label[i + 1] ) }].push_back( { X( i ) + 0.5 * cell, Y( i ) } );
		if ( y + 1 < H && inside[i + W] && label[i + W] >= 0 && label[i + W] != p )
			samples[{ std::min( p, label[i + W] ), std::max( p, label[i + W] ) }].push_back( { X( i ), Y( i ) + 0.5 * cell } );
	}
	const double cos3 = std::cos( 3.0 * pi / 180.0 );
	double foldLength = 0.0, weakLength = 0.0;
	// a height on the border of planes p and q kept within what was measured on them there (their cells within a metre,
	// 20 cm either way): a plane carried past where it was measured can climb - next to kch_cbd_1's 20 m tower a step
	// along the hall rose 7 m
	auto clampPQ = [&]( double px, double py, double pz, int p, int q )
	{
		const int rr = std::max( 1, static_cast<int>( std::lround( 1.0 * m / cell ) ) );
		const int gx = static_cast<int>( std::floor( ( px - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( py - y0 ) / cell ) );
		double lo = std::numeric_limits<double>::max(), hi = -lo;
		for ( int dy = -rr; dy <= rr; ++dy )
			for ( int dx = -rr; dx <= rr; ++dx )
			{
				const int xx = gx + dx, yy = gy + dy;
				if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
				const size_t i = static_cast<size_t>( yy ) * W + xx;
				if ( !has( i ) || ( label[i] != p && label[i] != q ) ) continue;
				lo = std::min( lo, static_cast<double>( z[i] ) );
				hi = std::max( hi, static_cast<double>( z[i] ) );
			}
		return hi >= lo ? std::max( lo - 0.2 * m, std::min( hi + 0.2 * m, pz ) ) : pz;
	};
	for ( const auto& kv : samples )
	{
		const Plane& A = planes[static_cast<size_t>( kv.first.first )];
		const Plane& B = planes[static_cast<size_t>( kv.first.second )];
		const std::vector<std::pair<double, double>>& s = kv.second;
		// its stretches: samples within 1.5 cells of each other
		std::vector<int> parent( s.size() );
		for ( size_t k = 0; k < s.size(); ++k ) parent[k] = static_cast<int>( k );
		{
			std::map<std::pair<long long, long long>, std::vector<size_t>> grid;
			for ( size_t k = 0; k < s.size(); ++k ) grid[{ static_cast<long long>( std::floor( s[k].first / cell ) ), static_cast<long long>( std::floor( s[k].second / cell ) ) }].push_back( k );
			for ( size_t k = 0; k < s.size(); ++k )
			{
				const long long gx = static_cast<long long>( std::floor( s[k].first / cell ) ), gy = static_cast<long long>( std::floor( s[k].second / cell ) );
				for ( long long dy = -2; dy <= 2; ++dy )
					for ( long long dx = -2; dx <= 2; ++dx )
					{
						const auto it = grid.find( { gx + dx, gy + dy } );
						if ( it == grid.end() ) continue;
						for ( size_t j : it->second )
							if ( j > k && std::hypot( s[j].first - s[k].first, s[j].second - s[k].second ) <= 1.5 * cell )
								parent[static_cast<size_t>( findRoot( parent, static_cast<int>( k ) ) )] = findRoot( parent, static_cast<int>( j ) );
					}
			}
		}
		std::map<int, std::vector<size_t>> runs;
		for ( size_t k = 0; k < s.size(); ++k ) runs[findRoot( parent, static_cast<int>( k ) )].push_back( k );
		for ( const auto& run : runs )
		{
			const std::vector<size_t>& r = run.second;
			if ( r.size() < 4 ) continue;
			double mx = 0, my = 0;
			for ( size_t k : r ) { mx += s[k].first; my += s[k].second; }
			mx /= r.size(); my /= r.size();
			double sxx = 0, sxy = 0, syy = 0;
			for ( size_t k : r ) { const double dx = s[k].first - mx, dy = s[k].second - my; sxx += dx * dx; sxy += dx * dy; syy += dy * dy; }
			const double ang = 0.5 * std::atan2( 2.0 * sxy, sxx - syy );
			const double ux = std::cos( ang ), uy = std::sin( ang );
			double t0 = std::numeric_limits<double>::max(), t1 = -t0;
			std::vector<double> gaps;
			for ( size_t k : r )
			{
				const double t = ( s[k].first - mx ) * ux + ( s[k].second - my ) * uy;
				t0 = std::min( t0, t ); t1 = std::max( t1, t );
				gaps.push_back( std::fabs( at( A, s[k].first, s[k].second ) - at( B, s[k].first, s[k].second ) ) );
			}
			std::nth_element( gaps.begin(), gaps.begin() + static_cast<long>( gaps.size() / 2 ), gaps.end() );
			const double gap = gaps[gaps.size() / 2];
			// the nodes at this stretch
			std::vector<std::pair<double, size_t>> ends;
			for ( size_t q = 0; q < nodes.size(); ++q )
			{
				const Node& N = nodes[q];
				if ( !std::binary_search( N.labels.begin(), N.labels.end(), kv.first.first ) || !std::binary_search( N.labels.begin(), N.labels.end(), kv.first.second ) ) continue;
				double dmin = std::numeric_limits<double>::max();
				for ( size_t k : r ) dmin = std::min( dmin, std::hypot( s[k].first - N.x, s[k].second - N.y ) );
				if ( dmin <= 1.2 * m ) ends.push_back( { ( N.x - mx ) * ux + ( N.y - my ) * uy, q } );
			}
			std::sort( ends.begin(), ends.end() );
			if ( gap <= 0.3 * m )
			{
				// a fold: straight, node to node. A real fold is sharp: the roof at the border is where the two planes meet;
				// a curved roof cut into planes is rounded there - 15 cm or more under where they meet over a ridge, over it
				// in a valley (each plane cuts through the curve)
				const double c = cosBetween( A, B );
				const double len = t1 - t0;
				const bool convexHere = at( A, cxOf[static_cast<size_t>( kv.first.first )], cyOf[static_cast<size_t>( kv.first.first )] )
				                      < at( B, cxOf[static_cast<size_t>( kv.first.first )], cyOf[static_cast<size_t>( kv.first.first )] );
				{
					std::vector<double> dev;
					for ( size_t k : r )
					{
						const double px = s[k].first, py = s[k].second;
						const int gx = static_cast<int>( std::floor( ( px - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( py - y0 ) / cell ) );
						if ( gx < 0 || gy < 0 || gx >= W || gy >= H ) continue;
						const size_t i = static_cast<size_t>( gy ) * W + gx;
						if ( !has( i ) ) continue;
						const double meet = 0.5 * ( at( A, px, py ) + at( B, px, py ) );
						dev.push_back( ( convexHere ? 1.0 : -1.0 ) * ( z[i] - meet ) );
					}
					foldLength += len;
					if ( !dev.empty() )
					{
						std::nth_element( dev.begin(), dev.begin() + static_cast<long>( dev.size() / 2 ), dev.end() );
						if ( dev[dev.size() / 2] < -0.15 * m ) weakLength += len;
					}
				}
				if ( c > cos3 || len < 1.0 * m ) continue;
				std::vector<std::pair<double, double>> pts;
				for ( const auto& e : ends ) pts.push_back( { nodes[e.second].x, nodes[e.second].y } );
				// an end with no node: the stretch's own end, on the line where the planes meet (on the outline when it is there)
				auto onLine = [&]( double px, double py )
				{
					const double da = A.a - B.a, db = A.b - B.b, dc = A.c - B.c, l2 = da * da + db * db;
					if ( l2 > 1e-12 )
					{
						const double off = ( da * px + db * py + dc ) / l2;
						if ( std::fabs( off ) * std::sqrt( l2 ) <= 1.0 * m ) { px -= da * off; py -= db * off; }
					}
					return std::make_pair( px, py );
				};
				const std::pair<double, double> e0 = onLine( mx + ux * t0, my + uy * t0 ), e1 = onLine( mx + ux * t1, my + uy * t1 );
				if ( ends.empty() ) { pts = { e0, e1 }; }
				else if ( ends.size() == 1 )
				{
					const double tn = ends.front().first;
					if ( tn - t0 > t1 - tn ) pts.insert( pts.begin(), e0 );
					else pts.push_back( e1 );
				}
				const bool convex = at( A, cxOf[static_cast<size_t>( kv.first.first )], cyOf[static_cast<size_t>( kv.first.first )] )
				                  < at( B, cxOf[static_cast<size_t>( kv.first.first )], cyOf[static_cast<size_t>( kv.first.first )] );
				for ( size_t k = 0; k + 1 < pts.size(); ++k )
				{
					RoofLine L;
					L.kind = convex ? RoofLine::Ridge : RoofLine::Valley;
					L.x0 = pts[k].first; L.y0 = pts[k].second;
					L.x1 = pts[k + 1].first; L.y1 = pts[k + 1].second;
					if ( std::hypot( L.x1 - L.x0, L.y1 - L.y0 ) < 0.5 * m ) continue;
					L.z0 = clampPQ( L.x0, L.y0, 0.5 * ( at( A, L.x0, L.y0 ) + at( B, L.x0, L.y0 ) ), kv.first.first, kv.first.second );
					L.z1 = clampPQ( L.x1, L.y1, 0.5 * ( at( A, L.x1, L.y1 ) + at( B, L.x1, L.y1 ) ), kv.first.first, kv.first.second );
					out.push_back( L );
				}
			}
			else
			{
				// a step: the border itself, at the top of the higher plane - the samples in a chain, then straightened
				if ( r.size() * cell < 1.5 * m ) continue;
				std::vector<size_t> chain;
				std::vector<unsigned char> used( s.size(), 0 );
				size_t cur = r.front();
				for ( size_t k : r ) if ( ( s[k].first - mx ) * ux + ( s[k].second - my ) * uy < ( s[cur].first - mx ) * ux + ( s[cur].second - my ) * uy ) cur = k;
				for ( ;; )
				{
					chain.push_back( cur );
					used[cur] = 1;
					double bestD = 3.0 * cell;
					size_t nextK = s.size();
					for ( size_t k : r )
					{
						if ( used[k] ) continue;
						const double d = std::hypot( s[k].first - s[cur].first, s[k].second - s[cur].second );
						if ( d < bestD ) { bestD = d; nextK = k; }
					}
					if ( nextK == s.size() ) break;
					cur = nextK;
				}
				if ( chain.size() < 4 ) continue;
				std::vector<std::pair<double, double>> pl;
				for ( size_t k : chain ) pl.push_back( s[k] );
				if ( std::hypot( pl.front().first - pl.back().first, pl.front().second - pl.back().second ) <= 2.0 * cell ) pl.push_back( pl.front() );
				// straightened: Douglas-Peucker, 30 cm
				std::vector<unsigned char> keep( pl.size(), 0 );
				keep.front() = keep.back() = 1;
				std::vector<std::pair<size_t, size_t>> st = { { 0, pl.size() - 1 } };
				while ( !st.empty() )
				{
					const auto seg = st.back();
					st.pop_back();
					if ( seg.second <= seg.first + 1 ) continue;
					const double ax = pl[seg.first].first, ay = pl[seg.first].second, bx = pl[seg.second].first, by = pl[seg.second].second;
					const double vl = std::hypot( bx - ax, by - ay );
					double worst = 0.0;
					size_t w = seg.first;
					for ( size_t k = seg.first + 1; k < seg.second; ++k )
					{
						const double d = vl > 0.0 ? std::fabs( ( pl[k].first - ax ) * ( by - ay ) - ( pl[k].second - ay ) * ( bx - ax ) ) / vl
						                          : std::hypot( pl[k].first - ax, pl[k].second - ay );
						if ( d > worst ) { worst = d; w = k; }
					}
					// (30 cm, or a cell and a half on a coarse grid: Madison's 1 m cells gave staircases)
					if ( worst > std::max( 0.3 * m, 1.5 * cell ) ) { keep[w] = 1; st.push_back( { seg.first, w } ); st.push_back( { w, seg.second } ); }
				}
				std::vector<std::pair<double, double>> pts;
				for ( size_t k = 0; k < pl.size(); ++k ) if ( keep[k] ) pts.push_back( pl[k] );
				// its ends at the nodes there
				for ( int e = 0; e < 2; ++e )
				{
					std::pair<double, double>& P = e ? pts.back() : pts.front();
					double bestD = 1.2 * m;
					for ( const auto& en : ends )
					{
						const double d = std::hypot( nodes[en.second].x - P.first, nodes[en.second].y - P.second );
						if ( d < bestD ) { bestD = d; P = { nodes[en.second].x, nodes[en.second].y }; }
					}
				}
				RoofLine L;
				L.kind = RoofLine::Step;
				L.x0 = pts.front().first; L.y0 = pts.front().second;
				L.x1 = pts.back().first; L.y1 = pts.back().second;
				// at the top of the higher of the two all along (the one higher on most of the border)
				int higherVotes = 0;
				for ( size_t k : r ) higherVotes += at( A, s[k].first, s[k].second ) > at( B, s[k].first, s[k].second ) ? 1 : -1;
				const Plane& top = higherVotes >= 0 ? A : B;
				for ( const auto& p : pts )
				{
					L.path.push_back( p.first );
					L.path.push_back( p.second );
					L.path.push_back( clampPQ( p.first, p.second, at( top, p.first, p.second ), kv.first.first, kv.first.second ) );
				}
				L.z0 = L.path[2];
				L.z1 = L.path.back();
				if ( pts.size() == 2 ) L.path.clear();
				out.push_back( L );
			}
		}
	}
	if ( planDebug ) std::fprintf( stderr, "PLAN folds %.1f m, weak %.1f m, %zu lines\n", foldLength / m, weakLength / m, out.size() );
	// (photogrammetry rounds sharp ridges a little too: kch_cbd.1's star pyramid had 37 % of its folds "rounded")
	if ( foldLength > 0.0 && weakLength > 0.45 * foldLength ) { out.clear(); return false; }
	// every point of a line within the roof's own heights there (the roof within a metre of it, 20 cm either way): a plane
	// carried past where it was measured can climb (two lines stood up out of kch_cbd_1's long hall like aerials)
	auto heightsNear = [&]( double px, double py, double& lo, double& hi ) -> bool
	{
		const int r = std::max( 1, static_cast<int>( std::lround( 1.0 * m / cell ) ) );
		const int gx = static_cast<int>( std::floor( ( px - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( py - y0 ) / cell ) );
		lo = std::numeric_limits<double>::max();
		hi = -lo;
		for ( int dy = -r; dy <= r; ++dy )
			for ( int dx = -r; dx <= r; ++dx )
			{
				const int xx = gx + dx, yy = gy + dy;
				if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
				const size_t i = static_cast<size_t>( yy ) * W + xx;
				if ( !has( i ) ) continue;
				lo = std::min( lo, static_cast<double>( z[i] ) );
				hi = std::max( hi, static_cast<double>( z[i] ) );
			}
		return hi >= lo;
	};
	auto clampZ = [&]( double px, double py, double& pz )
	{
		double lo, hi;
		if ( heightsNear( px, py, lo, hi ) ) pz = std::max( lo - 0.2 * m, std::min( hi + 0.2 * m, pz ) );
	};
	for ( RoofLine& L : out )
	{
		clampZ( L.x0, L.y0, L.z0 );
		clampZ( L.x1, L.y1, L.z1 );
		for ( size_t q = 0; q + 2 < L.path.size(); q += 3 ) clampZ( L.path[q], L.path[q + 1], L.path[q + 2] );
	}
	// ends at one point take one height - those within 50 cm of each other (a step's top and a tower's corner above it
	// meet in plan only)
	{
		std::vector<unsigned char> done( 2 * out.size(), 0 );
		for ( size_t a = 0; a < 2 * out.size(); ++a )
		{
			if ( done[a] ) continue;
			const double ax = a % 2 ? out[a / 2].x1 : out[a / 2].x0, ay = a % 2 ? out[a / 2].y1 : out[a / 2].y0;
			const double az = a % 2 ? out[a / 2].z1 : out[a / 2].z0;
			std::vector<size_t> same;
			double zsum = 0.0;
			for ( size_t b = a; b < 2 * out.size(); ++b )
			{
				const RoofLine& B = out[b / 2];
				if ( done[b] || std::hypot( ( b % 2 ? B.x1 : B.x0 ) - ax, ( b % 2 ? B.y1 : B.y0 ) - ay ) > 0.05 * m ) continue;
				if ( std::fabs( ( b % 2 ? B.z1 : B.z0 ) - az ) > 0.5 * m ) continue;
				same.push_back( b );
				zsum += b % 2 ? B.z1 : B.z0;
			}
			for ( size_t b : same ) done[b] = 1;
			if ( same.size() < 2 ) continue;
			const double zm = zsum / same.size();
			for ( size_t b : same )
			{
				RoofLine& B = out[b / 2];
				if ( b % 2 ) { B.z1 = zm; if ( B.path.size() >= 6 ) B.path.back() = zm; }
				else         { B.z0 = zm; if ( B.path.size() >= 6 ) B.path[2] = zm; }
			}
		}
	}
	return true;
}


std::vector<RoofLine> RoofWireframe( const std::vector<RoofPoint>& points, const Ring& outlineIn, double unit, double cell, RoofStats* stats )
{
	std::vector<RoofLine> lines;
	if ( stats ) *stats = RoofStats();
	if ( points.size() < 200 || outlineIn.size() < 3 || unit <= 0.0 || cell <= 0.0 ) return lines;
	const double m = unit; // one metre
	// ---- the height grid: per cell the top of the roof (the mean of the points within 15 cm of the highest), inside the outline ----
	double x0 = outlineIn[0].x, y0 = outlineIn[0].y, x1 = x0, y1 = y0;
	for ( const Point& p : outlineIn ) { x0 = std::min( x0, p.x ); y0 = std::min( y0, p.y ); x1 = std::max( x1, p.x ); y1 = std::max( y1, p.y ); }
	x0 -= cell; y0 -= cell;
	const int W = static_cast<int>( ( x1 - x0 ) / cell ) + 2, H = static_cast<int>( ( y1 - y0 ) / cell ) + 2;
	if ( W < 4 || H < 4 || static_cast<long long>( W ) * H > 8000000LL ) return lines;
	const size_t n = static_cast<size_t>( W ) * H;
	std::vector<float> top( n, -std::numeric_limits<float>::max() );
	for ( const RoofPoint& p : points )
	{
		const int cx = static_cast<int>( ( p.x - x0 ) / cell ), cy = static_cast<int>( ( p.y - y0 ) / cell );
		if ( cx < 0 || cy < 0 || cx >= W || cy >= H ) continue;
		float& t = top[static_cast<size_t>( cy ) * W + cx];
		t = std::max( t, static_cast<float>( p.z ) );
	}
	std::vector<double> sum( n, 0.0 );
	std::vector<int> cnt( n, 0 );
	for ( const RoofPoint& p : points )
	{
		const int cx = static_cast<int>( ( p.x - x0 ) / cell ), cy = static_cast<int>( ( p.y - y0 ) / cell );
		if ( cx < 0 || cy < 0 || cx >= W || cy >= H ) continue;
		const size_t i = static_cast<size_t>( cy ) * W + cx;
		if ( p.z >= top[i] - 0.15 * m ) { sum[i] += p.z; ++cnt[i]; }
	}
	std::vector<unsigned char> inside( n, 0 );
	{
		// the outline shrunk by nothing: a cell is in when its centre is (even-odd)
		for ( int y = 0; y < H; ++y )
		{
			const double py = y0 + ( y + 0.5 ) * cell;
			std::vector<double> xs;
			for ( size_t a = 0, b = outlineIn.size() - 1; a < outlineIn.size(); b = a++ )
			{
				const Point& p = outlineIn[a];
				const Point& q = outlineIn[b];
				if ( ( p.y > py ) != ( q.y > py ) ) xs.push_back( p.x + ( py - p.y ) * ( q.x - p.x ) / ( q.y - p.y ) );
			}
			std::sort( xs.begin(), xs.end() );
			for ( size_t k = 0; k + 1 < xs.size(); k += 2 )
			{
				const int a = std::max( 0, static_cast<int>( std::ceil( ( xs[k] - x0 ) / cell - 0.5 ) ) );
				const int b = std::min( W - 1, static_cast<int>( std::floor( ( xs[k + 1] - x0 ) / cell - 0.5 ) ) );
				for ( int x = a; x <= b; ++x ) inside[static_cast<size_t>( y ) * W + x] = 1;
			}
		}
	}
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	std::vector<float> z( n, NaN );
	size_t filled = 0;
	for ( size_t i = 0; i < n; ++i ) if ( inside[i] && cnt[i] > 0 ) { z[i] = static_cast<float>( sum[i] / cnt[i] ); ++filled; }
	if ( filled < 30 ) return lines;
	auto cx = [&]( size_t i ) { return x0 + ( static_cast<int>( i % W ) + 0.5 ) * cell; };
	auto cy = [&]( size_t i ) { return y0 + ( static_cast<int>( i / W ) + 0.5 ) * cell; };

	// a sparse scan (cells over 30 cm: a few points a square metre - airborne lidar): the roof planes grown over the
	// whole roof and the lines where they meet. Its cells are too few and too rough for the folds below (Autzen: 454
	// lines that way, 10 by the folds)
	if ( cell > 0.3 * m )
	{
		// ---- a plane through every cell's neighbourhood (5 x 5 cells, or about a metre and a half), and how well it fits ----
		struct Fit { double a = 0.0, b = 0.0, c = 0.0, rms = 1e30; };
		auto fitCells = [&]( const std::vector<size_t>& cells, Fit& f ) -> bool
		{
			// z = a (x - mx) + b (y - my) + c, least squares
			if ( cells.size() < 6 ) return false;
			double mx = 0, my = 0, mz = 0;
			for ( size_t i : cells ) { mx += cx( i ); my += cy( i ); mz += z[i]; }
			const double k = static_cast<double>( cells.size() );
			mx /= k; my /= k; mz /= k;
			double sxx = 0, sxy = 0, syy = 0, sxz = 0, syz = 0;
			for ( size_t i : cells )
			{
				const double dx = cx( i ) - mx, dy = cy( i ) - my, dz = z[i] - mz;
				sxx += dx * dx; sxy += dx * dy; syy += dy * dy; sxz += dx * dz; syz += dy * dz;
			}
			const double det = sxx * syy - sxy * sxy;
			if ( std::fabs( det ) < 1e-12 ) return false;
			f.a = ( sxz * syy - syz * sxy ) / det;
			f.b = ( syz * sxx - sxz * sxy ) / det;
			f.c = mz - f.a * mx - f.b * my;
			double r = 0.0;
			for ( size_t i : cells ) { const double e = z[i] - ( f.a * cx( i ) + f.b * cy( i ) + f.c ); r += e * e; }
			f.rms = std::sqrt( r / k );
			return true;
		};
		const int rad = std::max( 1, static_cast<int>( std::lround( 0.75 * m / cell ) ) );
		std::vector<Fit> local( n );
		std::vector<size_t> nb;
		for ( size_t i = 0; i < n; ++i )
		{
			if ( std::isnan( z[i] ) ) continue;
			const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
			nb.clear();
			for ( int dy = -rad; dy <= rad; ++dy )
				for ( int dx = -rad; dx <= rad; ++dx )
				{
					const int xx = x + dx, yy = y + dy;
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const size_t j = static_cast<size_t>( yy ) * W + xx;
					if ( !std::isnan( z[j] ) ) nb.push_back( j );
				}
			if ( nb.size() * 2 < static_cast<size_t>( ( 2 * rad + 1 ) * ( 2 * rad + 1 ) ) ) continue;
			fitCells( nb, local[i] );
		}

		// ---- the planes, grown from the smoothest cells: a neighbour joins when it lies on the plane (within 12 cm) and,
		// where its own neighbourhood is smooth, faces the same way (within 12 degrees) ----
		const double smooth = 0.06 * m, onPlane = 0.12 * m, cosTurn = std::cos( 12.0 * 3.14159265358979323846 / 180.0 );
		std::vector<int> region( n, -1 );
		std::vector<Fit> planes;
		std::vector<size_t> order;
		for ( size_t i = 0; i < n; ++i ) if ( local[i].rms <= smooth ) order.push_back( i );
		std::sort( order.begin(), order.end(), [&]( size_t a, size_t b ) { return local[a].rms < local[b].rms; } );
		const size_t minCells = static_cast<size_t>( std::ceil( 3.0 * m * m / ( cell * cell ) ) ); // a plane of 3 m2 or more
		auto cosBetween = []( const Fit& p, const Fit& q )
		{
			const double d = p.a * q.a + p.b * q.b + 1.0;
			return d / std::sqrt( ( p.a * p.a + p.b * p.b + 1.0 ) * ( q.a * q.a + q.b * q.b + 1.0 ) );
		};
		std::vector<size_t> members, stack;
		for ( size_t seed : order )
		{
			if ( region[seed] >= 0 ) continue;
			const int id = static_cast<int>( planes.size() );
			Fit plane = local[seed];
			members.assign( 1, seed );
			region[seed] = id;
			stack.assign( 1, seed );
			size_t refitAt = 16;
			while ( !stack.empty() )
			{
				const size_t i = stack.back();
				stack.pop_back();
				const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
				const int dxs[4] = { 1, -1, 0, 0 }, dys[4] = { 0, 0, 1, -1 };
				for ( int q = 0; q < 4; ++q )
				{
					const int xx = x + dxs[q], yy = y + dys[q];
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const size_t j = static_cast<size_t>( yy ) * W + xx;
					if ( region[j] >= 0 || std::isnan( z[j] ) ) continue;
					if ( std::fabs( z[j] - ( plane.a * cx( j ) + plane.b * cy( j ) + plane.c ) ) > onPlane ) continue;
					if ( local[j].rms <= 2.0 * smooth && cosBetween( local[j], plane ) < cosTurn ) continue;
					region[j] = id;
					members.push_back( j );
					stack.push_back( j );
				}
				if ( members.size() >= refitAt )
				{
					Fit f;
					if ( fitCells( members, f ) ) plane = f;
					refitAt = members.size() * 2;
				}
			}
			Fit f;
			if ( members.size() >= minCells && fitCells( members, f ) && f.rms <= 2.0 * smooth )
			{
				planes.push_back( f );
			}
			else
			{
				for ( size_t i : members ) region[i] = -2; // tried: not a plane (left for the borders)
			}
		}
		if ( planes.empty() ) return lines;
		// the cells left between the planes (the ridge itself, a gutter) go to the plane they lie on, two cells at most
		for ( int pass = 0; pass < 2; ++pass )
		{
			std::vector<int> next = region;
			for ( size_t i = 0; i < n; ++i )
			{
				if ( region[i] >= 0 || std::isnan( z[i] ) ) continue;
				const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
				double best = 0.25 * m;
				int who = -1;
				const int dxs[4] = { 1, -1, 0, 0 }, dys[4] = { 0, 0, 1, -1 };
				for ( int q = 0; q < 4; ++q )
				{
					const int xx = x + dxs[q], yy = y + dys[q];
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const int r = region[static_cast<size_t>( yy ) * W + xx];
					if ( r < 0 ) continue;
					const Fit& p = planes[static_cast<size_t>( r )];
					const double e = std::fabs( z[i] - ( p.a * cx( i ) + p.b * cy( i ) + p.c ) );
					if ( e < best ) { best = e; who = r; }
				}
				if ( who >= 0 ) next[i] = who;
			}
			region.swap( next );
		}
		std::vector<size_t> areaOf( planes.size(), 0 );
		for ( size_t i = 0; i < n; ++i ) if ( region[i] >= 0 ) ++areaOf[static_cast<size_t>( region[i] )];

		// ---- where two planes meet: the cells of one with a cell of the other within two cells ----
		std::map<std::pair<int, int>, std::vector<std::pair<double, double>>> border;
		const int reach = 2;
		for ( size_t i = 0; i < n; ++i )
		{
			const int r = region[i];
			if ( r < 0 ) continue;
			const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
			for ( int dy = 0; dy <= reach; ++dy )
				for ( int dx = -reach; dx <= reach; ++dx )
				{
					if ( dy == 0 && dx <= 0 ) continue;
					const int xx = x + dx, yy = y + dy;
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const size_t j = static_cast<size_t>( yy ) * W + xx;
					const int s = region[j];
					if ( s < 0 || s == r ) continue;
					border[{ std::min( r, s ), std::max( r, s ) }].push_back( { 0.5 * ( cx( i ) + cx( j ) ), 0.5 * ( cy( i ) + cy( j ) ) } );
				}
		}
		const double pi = 3.14159265358979323846;
		auto planeZ = [&]( const Fit& p, double x, double y ) { return p.a * x + p.b * y + p.c; };
		auto quantile = []( std::vector<double> v, double q )
		{
			if ( v.empty() ) return 0.0;
			const size_t k = static_cast<size_t>( q * ( v.size() - 1 ) );
			std::nth_element( v.begin(), v.begin() + static_cast<long>( k ), v.end() );
			return v[k];
		};
		// a border can meet in more than one place (two planes on either side of a dormer): each stretch on its own, split
		// where the border breaks off for more than a metre along its length
		std::vector<std::pair<std::pair<int, int>, std::vector<std::pair<double, double>>>> runs;
		for ( const auto& kv : border )
		{
			const std::vector<std::pair<double, double>>& s = kv.second;
			if ( s.size() < 4 ) continue;
			double bx = 0, by = 0;
			for ( const auto& p : s ) { bx += p.first; by += p.second; }
			bx /= s.size(); by /= s.size();
			double sxx = 0, sxy = 0, syy = 0;
			for ( const auto& p : s ) { const double dx = p.first - bx, dy = p.second - by; sxx += dx * dx; sxy += dx * dy; syy += dy * dy; }
			const double ang = 0.5 * std::atan2( 2.0 * sxy, sxx - syy );
			const double ux = std::cos( ang ), uy = std::sin( ang );
			std::vector<std::pair<double, size_t>> along;
			for ( size_t k = 0; k < s.size(); ++k ) along.push_back( { ( s[k].first - bx ) * ux + ( s[k].second - by ) * uy, k } );
			std::sort( along.begin(), along.end() );
			std::vector<std::pair<double, double>> run;
			for ( size_t k = 0; k < along.size(); ++k )
			{
				if ( k > 0 && along[k].first - along[k - 1].first > 1.0 * m )
				{
					runs.push_back( { kv.first, run } );
					run.clear();
				}
				run.push_back( s[along[k].second] );
			}
			runs.push_back( { kv.first, run } );
		}
		for ( const auto& kv : runs )
		{
			const std::vector<std::pair<double, double>>& s = kv.second;
			if ( s.size() < 4 ) continue;
			// the border as it lies on the ground: at least a metre and a half long
			double bx = 0, by = 0;
			for ( const auto& p : s ) { bx += p.first; by += p.second; }
			bx /= s.size(); by /= s.size();
			double sxx = 0, sxy = 0, syy = 0;
			for ( const auto& p : s ) { const double dx = p.first - bx, dy = p.second - by; sxx += dx * dx; sxy += dx * dy; syy += dy * dy; }
			const double ang = 0.5 * std::atan2( 2.0 * sxy, sxx - syy );
			double ux = std::cos( ang ), uy = std::sin( ang );
			std::vector<double> ts;
			for ( const auto& p : s ) ts.push_back( ( p.first - bx ) * ux + ( p.second - by ) * uy );
			const double t0 = quantile( ts, 0.03 ), t1 = quantile( ts, 0.97 );
			if ( t1 - t0 < 1.5 * m ) continue;
			const Fit& A = planes[static_cast<size_t>( kv.first.first )];
			const Fit& B = planes[static_cast<size_t>( kv.first.second )];
			std::vector<double> gaps;
			for ( const auto& p : s ) gaps.push_back( std::fabs( planeZ( A, p.first, p.second ) - planeZ( B, p.first, p.second ) ) );
			const double gap = quantile( gaps, 0.5 );
			const double turn = std::acos( std::max( -1.0, std::min( 1.0, cosBetween( A, B ) ) ) ) * 180.0 / pi;
			RoofLine L;
			if ( gap <= 0.3 * m && turn >= 8.0 )
			{
				// the planes cut each other along the border: (aA - aB) x + (bA - bB) y + (cA - cB) = 0
				const double da = A.a - B.a, db = A.b - B.b, dc = A.c - B.c, len = std::hypot( da, db );
				if ( len < 1e-9 ) continue;
				// the line's direction and a point on it nearest the border's middle
				const double lx = -db / len, ly = da / len;
				const double off = ( da * bx + db * by + dc ) / ( len * len );
				const double px = bx - da * off, py = by - db * off;
				std::vector<double> tl, dist;
				for ( const auto& p : s )
				{
					tl.push_back( ( p.first - px ) * lx + ( p.second - py ) * ly );
					dist.push_back( std::fabs( ( p.first - px ) * ( -ly ) + ( p.second - py ) * lx ) );
				}
				if ( quantile( dist, 0.5 ) > 1.0 * m ) continue; // the border does not run along where the planes cut: not a ridge
				const double a0 = quantile( tl, 0.03 ) - 0.5 * cell, a1 = quantile( tl, 0.97 ) + 0.5 * cell;
				L.x0 = px + lx * a0; L.y0 = py + ly * a0; L.z0 = planeZ( A, L.x0, L.y0 );
				L.x1 = px + lx * a1; L.y1 = py + ly * a1; L.z1 = planeZ( A, L.x1, L.y1 );
				// a ridge or a hip: on its own side each plane is the lower one (the roof falls away from the line); a valley: the higher
				double ax = 0, ay = 0;
				size_t na = 0;
				for ( size_t i = 0; i < n; ++i )
					if ( region[i] == kv.first.first ) { ax += cx( i ); ay += cy( i ); ++na; }
				if ( !na ) continue;
				ax /= na; ay /= na;
				const bool convex = planeZ( A, ax, ay ) < planeZ( B, ax, ay );
				// the roof itself has to be at the line's height along it (within 25 cm, at half of it or more): two planes can
				// cut each other a metre off where their cells actually meet (a curved or a broken roof)
				{
					const double len2 = std::hypot( L.x1 - L.x0, L.y1 - L.y0 );
					const int steps = std::max( 2, static_cast<int>( len2 / cell ) );
					int seen = 0, onIt = 0;
					for ( int k = 0; k <= steps; ++k )
					{
						const double t = static_cast<double>( k ) / steps;
						const double qx = L.x0 + t * ( L.x1 - L.x0 ), qy = L.y0 + t * ( L.y1 - L.y0 ), qz = L.z0 + t * ( L.z1 - L.z0 );
						const int gx = static_cast<int>( ( qx - x0 ) / cell ), gy = static_cast<int>( ( qy - y0 ) / cell );
						double best = std::numeric_limits<double>::max();
						for ( int dy = -1; dy <= 1; ++dy )
							for ( int dx = -1; dx <= 1; ++dx )
							{
								const int xx = gx + dx, yy = gy + dy;
								if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
								const float zz = z[static_cast<size_t>( yy ) * W + xx];
								if ( !std::isnan( zz ) ) best = std::min( best, std::fabs( zz - qz ) );
							}
						if ( best == std::numeric_limits<double>::max() ) continue;
						++seen;
						onIt += best <= 0.25 * m ? 1 : 0;
					}
					if ( seen < 3 || onIt * 2 < seen ) continue;
				}
				const double slope = std::fabs( L.z1 - L.z0 ) / std::max( 1e-9, std::hypot( L.x1 - L.x0, L.y1 - L.y0 ) );
				L.kind = !convex ? RoofLine::Valley : ( slope < std::tan( 6.0 * pi / 180.0 ) ? RoofLine::Ridge : RoofLine::Hip );
			}
			else if ( gap >= 0.5 * m && quantile( gaps, 0.2 ) >= 0.35 * m && t1 - t0 >= 2.5 * m
			          && std::min( areaOf[static_cast<size_t>( kv.first.first )], areaOf[static_cast<size_t>( kv.first.second )] ) * cell * cell >= 5.0 * m * m )
			{
				// a jump in height: the border, drawn along the top of the higher plane
				L.kind = RoofLine::Step;
				L.x0 = bx + ux * t0; L.y0 = by + uy * t0;
				L.x1 = bx + ux * t1; L.y1 = by + uy * t1;
				L.z0 = std::max( planeZ( A, L.x0, L.y0 ), planeZ( B, L.x0, L.y0 ) );
				L.z1 = std::max( planeZ( A, L.x1, L.y1 ), planeZ( B, L.x1, L.y1 ) );
				// the border has to be a line, not a ragged patch (a chimney, a tank on a flat roof)
				std::vector<double> off;
				for ( const auto& p : s ) off.push_back( std::fabs( ( p.first - bx ) * ( -uy ) + ( p.second - by ) * ux ) );
				if ( quantile( off, 0.5 ) > 0.5 * m ) continue;
			}
			else
			{
				continue; // the same roof, split by noise
			}
			lines.push_back( L );
			if ( stats )
			{
				switch ( L.kind )
				{
					case RoofLine::Ridge: ++stats->ridges; break;
					case RoofLine::Hip: ++stats->hips; break;
					case RoofLine::Valley: ++stats->valleys; break;
					default: ++stats->steps; break;
				}
			}
		}
		{
			std::vector<RoofLine> plan;
			if ( roofPlan( z, inside, W, H, x0, y0, cell, m, outlineIn, plan ) )
			{
				lines.swap( plan );
				for ( RoofLine& L : lines )
					if ( L.kind == RoofLine::Ridge && std::fabs( L.z1 - L.z0 ) >= std::tan( 6.0 * pi / 180.0 ) * std::max( 1e-9, std::hypot( L.x1 - L.x0, L.y1 - L.y0 ) ) )
						L.kind = RoofLine::Hip;
			}
			else
				tidyRoofLines( lines, outlineIn, m, std::vector<unsigned char>() );
		}
		if ( stats )
		{
			stats->planes = planes.size();
			for ( size_t a : areaOf ) stats->planeArea += a * cell * cell / ( m * m );
			stats->ridges = stats->hips = stats->valleys = stats->steps = 0;
			for ( const RoofLine& L : lines )
			{
				switch ( L.kind )
				{
					case RoofLine::Ridge: ++stats->ridges; break;
					case RoofLine::Hip: ++stats->hips; break;
					case RoofLine::Valley: ++stats->valleys; break;
					default: ++stats->steps; break;
				}
			}
		}
		return lines;
	}

	// ---- the roof's folds and steps. A plane through every cell's neighbourhood (half a metre round it); across each cell,
	// in eight directions, the planes a little way to either side of it: a fold where they face apart (15 degrees or more,
	// both sides smooth), a step where they are 35 cm or more apart in height there. (Planes grown over the whole roof, as
	// before, missed the folds of a pleated roof: the Sarawak assembly hall's 36 folds turn about 7 degrees each from the
	// next facet - too little to part the planes - and its long thin facets came out as scraps, 16 hips and 10 valleys.)
	const double pi = 3.14159265358979323846;
	const int rf = std::max( 1, static_cast<int>( std::lround( 0.5 * m / cell ) ) );
	const int windowCells = ( 2 * rf + 1 ) * ( 2 * rf + 1 );
	struct Fit
	{
		double a = 0.0, b = 0.0, c = 0.0; // z = a dx + b dy + c, dx and dy from the cell's centre
		bool smooth = false;
	};
	std::vector<Fit> local( n );
	for ( size_t i = 0; i < n; ++i )
	{
		if ( std::isnan( z[i] ) ) continue;
		const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
		double s = 0, sx = 0, sy = 0, sz = 0, sxx = 0, syy = 0, sxy = 0, sxz = 0, syz = 0, szz = 0;
		for ( int dy = -rf; dy <= rf; ++dy )
			for ( int dx = -rf; dx <= rf; ++dx )
			{
				const int xx = x + dx, yy = y + dy;
				if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
				const float zz = z[static_cast<size_t>( yy ) * W + xx];
				if ( std::isnan( zz ) ) continue;
				const double X = dx * cell, Y = dy * cell, Z = zz - z[i];
				s += 1.0; sx += X; sy += Y; sz += Z; sxx += X * X; syy += Y * Y; sxy += X * Y; sxz += X * Z; syz += Y * Z; szz += Z * Z;
			}
		if ( s < 0.7 * windowCells ) continue;
		const double mx = sx / s, my = sy / s, mz = sz / s;
		const double vxx = sxx / s - mx * mx, vyy = syy / s - my * my, vxy = sxy / s - mx * my;
		const double vxz = sxz / s - mx * mz, vyz = syz / s - my * mz, vzz = szz / s - mz * mz;
		const double det = vxx * vyy - vxy * vxy;
		if ( std::fabs( det ) < 1e-12 ) continue;
		Fit& f = local[i];
		f.a = ( vxz * vyy - vyz * vxy ) / det;
		f.b = ( vyz * vxx - vxz * vxy ) / det;
		f.c = z[i] + mz - f.a * mx - f.b * my;
		f.smooth = std::sqrt( std::max( 0.0, vzz - f.a * vxz - f.b * vyz ) ) <= 0.06 * m;
	}
	const int r = rf + 1; // each side's plane from cells clear of the cell itself
	int ox[8], oy[8], ux[8], uy[8];
	for ( int k = 0; k < 8; ++k )
	{
		const double t = k * pi / 8.0;
		ox[k] = static_cast<int>( std::lround( std::cos( t ) * r ) );
		oy[k] = static_cast<int>( std::lround( std::sin( t ) * r ) );
		ux[k] = static_cast<int>( std::lround( std::cos( t ) ) );
		uy[k] = static_cast<int>( std::lround( std::sin( t ) ) );
	}
	std::vector<float> fold( n, 0.0f ), jump( n, 0.0f );
	std::vector<unsigned char> foldDir( n, 0 ), convex( n, 0 );
	for ( size_t i = 0; i < n; ++i )
	{
		if ( std::isnan( z[i] ) ) continue;
		const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
		for ( int k = 0; k < 8; ++k )
		{
			const int xa = x + ox[k], ya = y + oy[k], xb = x - ox[k], yb = y - oy[k];
			if ( xa < 0 || ya < 0 || xa >= W || ya >= H || xb < 0 || yb < 0 || xb >= W || yb >= H ) continue;
			const Fit& A = local[static_cast<size_t>( ya ) * W + xa];
			const Fit& B = local[static_cast<size_t>( yb ) * W + xb];
			if ( !A.smooth && !B.smooth ) continue;
			// each side's plane carried to this cell (a rough side: its own height)
			const float rawA = z[static_cast<size_t>( ya ) * W + xa], rawB = z[static_cast<size_t>( yb ) * W + xb];
			const double za = A.smooth ? A.c - ( A.a * ox[k] + A.b * oy[k] ) * cell : rawA;
			const double zb = B.smooth ? B.c + ( B.a * ox[k] + B.b * oy[k] ) * cell : rawB;
			if ( std::isnan( za ) || std::isnan( zb ) ) continue;
			const double gap = std::fabs( za - zb );
			if ( gap > 0.35 * m )
			{
				// a step: the higher side smooth - a roof standing over whatever is below it (the Sarawak assembly hall's
				// golden roof over the louvred ring round it); a rough thing standing on a roof is no step of the roof
				if ( za > zb ? A.smooth : B.smooth ) jump[i] = std::max( jump[i], static_cast<float>( gap ) );
				continue;
			}
			if ( !A.smooth || !B.smooth ) continue;
			const double dot = ( A.a * B.a + A.b * B.b + 1.0 ) / std::sqrt( ( A.a * A.a + A.b * A.b + 1.0 ) * ( B.a * B.a + B.b * B.b + 1.0 ) );
			const double angle = std::acos( std::max( -1.0, std::min( 1.0, dot ) ) ) * 180.0 / pi;
			if ( angle > fold[i] )
			{
				fold[i]    = static_cast<float>( angle );
				foldDir[i] = static_cast<unsigned char>( k );
				// a ridge or a hip when the roof falls away more steeply past it (the slope along the way across drops)
				convex[i] = ( A.a * ox[k] + A.b * oy[k] ) < ( B.a * ox[k] + B.b * oy[k] ) ? 1 : 0;
			}
		}
	}
	// ---- the line cells: a fold's strongest cell across it; a step's top edge (the higher cell where the next one is
	// lower by most of the step - from the planes, not the cells, the step is the same for a metre either side of it)
	struct Cand
	{
		double x = 0.0, y = 0.0, strength = 0.0;
		int kind = 0; // 0 valley, 1 ridge or hip, 2 step
	};
	std::vector<Cand> cands;
	std::vector<int> candAt( n, -1 );
	// (folds of 9 to 15 degrees too: they carry a fold on where it flattens, and make up a fold of its own only 3 m long or
	// more - the Sarawak assembly hall's pleats came out half-drawn at 15. A weak one has to stand out across it: a roof
	// curved evenly - a dome, a barrel vault - folds as much in every cell)
	const double minFold = 15.0, weakFold = 9.0, minJump = 0.5 * m;
	auto foldAt = [&]( int xx, int yy ) { return ( xx < 0 || yy < 0 || xx >= W || yy >= H ) ? 0.0f : fold[static_cast<size_t>( yy ) * W + xx]; };
	for ( size_t i = 0; i < n; ++i )
	{
		if ( !inside[i] || std::isnan( z[i] ) ) continue;
		const int x = static_cast<int>( i % W ), y = static_cast<int>( i / W );
		if ( fold[i] >= weakFold )
		{
			const int k = foldDir[i];
			const float f1 = foldAt( x + ux[k], y + uy[k] ), f2 = foldAt( x - ux[k], y - uy[k] );
			if ( fold[i] >= f1 && fold[i] >= f2 && ( fold[i] >= minFold || fold[i] >= std::min( f1, f2 ) + 1.5f ) )
			{
				candAt[i] = static_cast<int>( cands.size() );
				cands.push_back( { cx( i ), cy( i ), fold[i] / minFold, convex[i] ? 1 : 0 } );
				continue;
			}
		}
		if ( jump[i] >= minJump )
		{
			double drop = 0.0;
			const int dxs[4] = { 1, -1, 0, 0 }, dys[4] = { 0, 0, 1, -1 };
			for ( int q = 0; q < 4; ++q )
			{
				const int xx = x + dxs[q], yy = y + dys[q];
				if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
				const float zz = z[static_cast<size_t>( yy ) * W + xx];
				if ( !std::isnan( zz ) ) drop = std::max( drop, static_cast<double>( z[i] - zz ) );
			}
			if ( drop >= 0.5 * jump[i] )
			{
				candAt[i] = static_cast<int>( cands.size() );
				cands.push_back( { cx( i ), cy( i ), jump[i] / minJump, 2 } );
			}
		}
	}
	const bool roofDebug = std::getenv( "LCM_ROOF_DEBUG" ) != nullptr;
	if ( roofDebug )
	{
		size_t smoothCells = 0, foldCells = 0, steps = 0;
		for ( size_t i = 0; i < n; ++i ) { smoothCells += local[i].smooth ? 1 : 0; foldCells += fold[i] >= minFold ? 1 : 0; }
		for ( const Cand& c : cands ) steps += c.kind == 2 ? 1 : 0;
		std::fprintf( stderr, "ROOF %d x %d cells of %.3f, %zu with a height, %zu smooth, %zu folded, %zu line cells (%zu steps), %zu points\n", W, H, cell,
		              filled, smoothCells, foldCells, cands.size(), steps, points.size() );
		char path[512];
		std::snprintf( path, sizeof( path ), "%s/roofz_%dx%d.f32", std::getenv( "LCM_ROOF_DEBUG" ), W, H );
		if ( FILE* f = std::fopen( path, "wb" ) )
		{
			std::fwrite( z.data(), sizeof( float ), z.size(), f );
			std::fclose( f );
		}
	}
	if ( cands.size() < 4 ) return lines;

	// ---- the line cells into straight lines: from the strongest, along its direction (the cells of its kind within a
	// metre), every cell of the same kind within 30 cm of the line with no gap over 80 cm; refitted and walked again
	const double corridor = std::max( 0.3 * m, 1.0 * cell ), gapMax = std::max( 0.8 * m, 2.5 * cell ), minLen = 1.5 * m;
	std::vector<unsigned char> used( cands.size(), 0 );
	std::vector<unsigned> stampOf( cands.size(), 0 );
	unsigned stamp = 0;
	auto cellIndex = [&]( double qx, double qy ) -> long long
	{
		const int gx = static_cast<int>( std::floor( ( qx - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( qy - y0 ) / cell ) );
		if ( gx < 0 || gy < 0 || gx >= W || gy >= H ) return -1;
		return static_cast<long long>( gy ) * W + gx;
	};
	// the candidates within 'width' of the line through (px, py) along (dx, dy), walked both ways while they keep coming
	// (kind < 0: any kind, and the whole length from tFrom to tTo instead)
	auto walk = [&]( double px, double py, double dx, double dy, int kind, double width, std::vector<size_t>& out, double tFrom = 0.0, double tTo = 0.0 )
	{
		out.clear();
		++stamp;
		const double stepLen = 0.5 * cell;
		for ( int sgn = -1; sgn <= 1; sgn += 2 )
		{
			double lastHit = 0.0;
			for ( double t = 0.0;; t += stepLen )
			{
				if ( kind >= 0 ? t - lastHit > gapMax : ( sgn > 0 ? t > tTo : -t < tFrom ) ) break;
				if ( t > 20000.0 * cell ) break;
				const double qx = px + sgn * t * dx, qy = py + sgn * t * dy;
				for ( double w = -width; w <= width + 1e-9; w += stepLen )
				{
					const long long ci = cellIndex( qx - w * dy, qy + w * dx );
					if ( ci < 0 ) continue;
					const int c = candAt[static_cast<size_t>( ci )];
					if ( c < 0 || used[static_cast<size_t>( c )] || stampOf[static_cast<size_t>( c )] == stamp ) continue;
					if ( kind >= 0 && cands[static_cast<size_t>( c )].kind != kind ) continue;
					const double off = std::fabs( ( cands[static_cast<size_t>( c )].x - px ) * ( -dy ) + ( cands[static_cast<size_t>( c )].y - py ) * dx );
					if ( off > width ) continue;
					stampOf[static_cast<size_t>( c )] = stamp;
					out.push_back( static_cast<size_t>( c ) );
					lastHit = t;
				}
			}
		}
	};
	// the principal direction and centre of a set of candidates
	auto axis = [&]( const std::vector<size_t>& set, double& px, double& py, double& dx, double& dy )
	{
		px = 0.0; py = 0.0;
		for ( size_t c : set ) { px += cands[c].x; py += cands[c].y; }
		px /= set.size(); py /= set.size();
		double sxx = 0, sxy = 0, syy = 0;
		for ( size_t c : set ) { const double ex = cands[c].x - px, ey = cands[c].y - py; sxx += ex * ex; sxy += ex * ey; syy += ey * ey; }
		const double ang = 0.5 * std::atan2( 2.0 * sxy, sxx - syy );
		dx = std::cos( ang ); dy = std::sin( ang );
	};
	auto zNear = [&]( double qx, double qy, int mode ) -> double // mode > 0: the highest cell next to it, < 0: the lowest
	{
		const int gx = static_cast<int>( std::floor( ( qx - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( qy - y0 ) / cell ) );
		for ( int rr = 1; rr <= 3; ++rr )
		{
			double best = std::numeric_limits<double>::quiet_NaN();
			for ( int dy = -rr; dy <= rr; ++dy )
				for ( int dx = -rr; dx <= rr; ++dx )
				{
					const int xx = gx + dx, yy = gy + dy;
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const float zz = z[static_cast<size_t>( yy ) * W + xx];
					if ( std::isnan( zz ) ) continue;
					if ( std::isnan( best ) || ( mode > 0 ? zz > best : zz < best ) ) best = zz;
				}
			if ( !std::isnan( best ) ) return best;
		}
		return std::numeric_limits<double>::quiet_NaN();
	};
	std::vector<size_t> seeds( cands.size() );
	for ( size_t i = 0; i < seeds.size(); ++i ) seeds[i] = i;
	std::sort( seeds.begin(), seeds.end(), [&]( size_t a, size_t b ) { return cands[a].strength > cands[b].strength; } );
	std::vector<size_t> nearby, run;
	for ( size_t s : seeds )
	{
		if ( used[s] ) continue;
		const Cand& S = cands[s];
		// its direction: its kind's cells within a metre
		nearby.clear();
		{
			const int reachCells = static_cast<int>( std::ceil( 1.0 * m / cell ) );
			const int gx = static_cast<int>( std::floor( ( S.x - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( S.y - y0 ) / cell ) );
			for ( int dy = -reachCells; dy <= reachCells; ++dy )
				for ( int dx = -reachCells; dx <= reachCells; ++dx )
				{
					const int xx = gx + dx, yy = gy + dy;
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const int c = candAt[static_cast<size_t>( yy ) * W + xx];
					if ( c < 0 || used[static_cast<size_t>( c )] || cands[static_cast<size_t>( c )].kind != S.kind ) continue;
					if ( std::hypot( cands[static_cast<size_t>( c )].x - S.x, cands[static_cast<size_t>( c )].y - S.y ) <= 1.0 * m ) nearby.push_back( static_cast<size_t>( c ) );
				}
		}
		if ( nearby.size() < 4 ) { used[s] = 1; continue; }
		double px, py, dx, dy;
		axis( nearby, px, py, dx, dy );
		px = S.x; py = S.y;
		run.clear();
		for ( int pass = 0; pass < 3; ++pass )
		{
			walk( px, py, dx, dy, S.kind, corridor, run );
			if ( run.size() < 4 ) break;
			axis( run, px, py, dx, dy );
		}
		if ( run.size() < 4 ) { used[s] = 1; continue; }
		double t0 = std::numeric_limits<double>::max(), t1 = -t0;
		for ( size_t c : run )
		{
			const double t = ( cands[c].x - px ) * dx + ( cands[c].y - py ) * dy;
			t0 = std::min( t0, t ); t1 = std::max( t1, t );
		}
		const double len = t1 - t0;
		// (a step 2.5 m long or more: shorter ones were bits of a roof's slope worn by the scan - a ring of them round the
		// Sarawak assembly hall's spire - not a part of the roof standing higher)
		// (a fold of weak cells only: 3 m or more, and dense along it)
		const bool weakSeed = S.kind != 2 && S.strength < 1.0;
		if ( len < ( S.kind == 2 ? 2.5 * m : weakSeed ? 3.0 * m : minLen ) || run.size() < ( weakSeed ? 0.6 : 0.5 ) * len / cell ) { used[s] = 1; continue; }
		// the cells along it (of any kind, within 45 cm) are this line's
		{
			std::vector<size_t> along;
			walk( px, py, dx, dy, -1, std::max( 0.45 * m, 1.5 * cell ), along, t0 - 0.3 * m, t1 + 0.3 * m );
			for ( size_t c : along ) used[c] = 1;
			for ( size_t c : run ) used[c] = 1;
			used[s] = 1;
		}
		if ( S.kind == 2 )
		{
			// a step runs its whole length with the roof higher on one side: looked at across it in nine places, 6 of them
			// 40 cm or more higher on the same side (round the Sarawak assembly hall's spire, where its folds crowd together,
			// bits of slope passed as steps)
			const double d = std::max( 0.5 * m, 2.0 * cell );
			auto zAt = [&]( double qx, double qy )
			{
				const long long ci = cellIndex( qx, qy );
				return ci < 0 ? std::numeric_limits<double>::quiet_NaN() : static_cast<double>( z[static_cast<size_t>( ci )] );
			};
			int up = 0, down = 0;
			for ( int q = 0; q < 9; ++q )
			{
				const double t = t0 + ( t1 - t0 ) * ( q + 0.5 ) / 9.0;
				const double qx = px + dx * t, qy = py + dy * t;
				const double za = zAt( qx - dy * d, qy + dx * d ), zb = zAt( qx + dy * d, qy - dx * d );
				if ( std::isnan( za ) || std::isnan( zb ) ) continue;
				if ( za - zb >= 0.4 * m ) ++up;
				else if ( zb - za >= 0.4 * m ) ++down;
			}
			if ( std::max( up, down ) < 6 ) continue;
		}
		RoofLine L;
		L.x0 = px + dx * t0; L.y0 = py + dy * t0;
		L.x1 = px + dx * t1; L.y1 = py + dy * t1;
		const int mode = S.kind == 0 ? -1 : 1;
		L.z0 = zNear( L.x0, L.y0, mode );
		L.z1 = zNear( L.x1, L.y1, mode );
		if ( std::isnan( L.z0 ) || std::isnan( L.z1 ) ) continue;
		L.kind = S.kind == 2 ? RoofLine::Step : S.kind == 0 ? RoofLine::Valley : RoofLine::Ridge; // (ridge or hip: below)
		lines.push_back( L );
	}
	// ---- each fold carried on, both ways, to where the roof stops folding along it: looked at across the line (35 cm
	// either side, three places 25 cm apart along it, the best of the cell either side), a ridge stands over its sides by
	// half as much as where it was found (4 cm at least), a valley as far under them; gaps up to 60 cm are crossed, and
	// half of the last metre must show it. The planes either side need half a metre of even
	// roof, so a fold was lost where the facets narrow - towards the spire of the Sarawak assembly hall, where its 36
	// pleats meet - and where the roof's edge is near ("not fully line the roof - I want it completed", 24 Oct)
	{
		const double d = std::max( 0.35 * m, 1.5 * cell ), stepLen = 0.5 * cell, gapMax = 0.6 * m, rise = 0.04 * m;
		auto zCell = [&]( double qx, double qy ) -> double
		{
			const long long ci = cellIndex( qx, qy );
			if ( ci < 0 || !inside[static_cast<size_t>( ci )] ) return std::numeric_limits<double>::quiet_NaN();
			return z[static_cast<size_t>( ci )];
		};
		// how far the fold at (qx, qy) along (ax, ay) stands out of its sides (valleys: sinks), NaN off the roof
		auto crest = [&]( double qx, double qy, double ax, double ay, int sgn ) -> double
		{
			double best = std::numeric_limits<double>::quiet_NaN();
			for ( double w : { -cell, 0.0, cell } )
			{
				double sum = 0.0;
				int k = 0;
				for ( double a : { -0.25 * m, 0.0, 0.25 * m } )
				{
					const double bx = qx + ax * a - ay * w, by = qy + ay * a + ax * w;
					const double zc = zCell( bx, by ), zl = zCell( bx - ay * d, by + ax * d ), zr = zCell( bx + ay * d, by - ax * d );
					if ( std::isnan( zc ) || std::isnan( zl ) || std::isnan( zr ) ) continue;
					sum += sgn * ( zc - 0.5 * ( zl + zr ) );
					++k;
				}
				if ( k >= 2 && ( std::isnan( best ) || sum / k > best ) ) best = sum / k;
			}
			return best;
		};
		for ( RoofLine& L : lines )
		{
			if ( L.kind == RoofLine::Step ) continue;
			const double len = std::hypot( L.x1 - L.x0, L.y1 - L.y0 );
			if ( len <= 0.0 ) continue;
			const double ax = ( L.x1 - L.x0 ) / len, ay = ( L.y1 - L.y0 ) / len;
			const int sgn = L.kind == RoofLine::Valley ? -1 : 1;
			// how far the fold stands out where it was found: it is followed only as strong as half of that, and not at
			// all when that is under 8 cm (a drone scan's noise on a flat roof stands 4 cm out here and there - kch_cbd_1's
			// hips were carried right across its roofs)
			double ownCrest = 0.0;
			{
				std::vector<double> cs;
				for ( double t = 0.0; t <= len; t += stepLen )
				{
					const double c = crest( L.x0 + ax * t, L.y0 + ay * t, ax, ay, sgn );
					if ( !std::isnan( c ) ) cs.push_back( c );
				}
				if ( !cs.empty() )
				{
					std::nth_element( cs.begin(), cs.begin() + static_cast<long>( cs.size() / 2 ), cs.end() );
					ownCrest = cs[cs.size() / 2];
				}
			}
			if ( ownCrest < 2.0 * rise ) continue;
			const double need = std::max( rise, 0.5 * ownCrest );
			const int window = std::max( 2, static_cast<int>( std::ceil( 1.0 * m / stepLen ) ) );
			for ( int end = 0; end < 2; ++end )
			{
				const double ex = end ? L.x1 : L.x0, ey = end ? L.y1 : L.y0, e = end ? 1.0 : -1.0;
				double reached = 0.0;
				double lastZ = zNear( ex, ey, sgn );
				std::vector<unsigned char> recent; // the last metre: where the fold was seen
				// (never more than its own length again)
				for ( double t = stepLen; t < std::min( 40.0 * m, len ); t += stepLen )
				{
					const double qx = ex + e * ax * t, qy = ey + e * ay * t;
					const double c = crest( qx, qy, ax, ay, sgn );
					if ( std::isnan( c ) ) break; // off the roof
					// the roof's edge: it drops away (or something stands up) by 50 cm from one step to the next
					const double qz = zNear( qx, qy, sgn );
					if ( !std::isnan( qz ) && !std::isnan( lastZ ) && std::fabs( qz - lastZ ) > 0.5 * m ) break;
					if ( !std::isnan( qz ) ) lastZ = qz;
					recent.push_back( c >= need ? 1 : 0 );
					if ( c >= need ) reached = t;
					else if ( t - reached > gapMax ) break;
					if ( static_cast<int>( recent.size() ) >= window )
					{
						int seen = 0;
						for ( size_t q = recent.size() - static_cast<size_t>( window ); q < recent.size(); ++q ) seen += recent[q];
						if ( 2 * seen < window ) break;
					}
				}
				if ( reached <= 0.0 ) continue;
				const double nx = ex + e * ax * reached, ny = ey + e * ay * reached;
				const double nz = zNear( nx, ny, sgn );
				if ( std::isnan( nz ) ) continue;
				if ( end ) { L.x1 = nx; L.y1 = ny; L.z1 = nz; }
				else       { L.x0 = nx; L.y0 = ny; L.z0 = nz; }
			}
		}
	}
	// ---- a line broken by a gap (a patch of points under the roof, a fold worn flat for a metre) is one line: two of the
	// same kind running on the same line within 5 degrees and 30 cm, under 3 m apart, are joined end to end
	const double sin5 = std::sin( 5.0 * pi / 180.0 );
	for ( bool joined = true; joined; )
	{
		joined = false;
		for ( size_t i = 0; i < lines.size() && !joined; ++i )
		{
			RoofLine& A = lines[i];
			const double la = std::hypot( A.x1 - A.x0, A.y1 - A.y0 );
			if ( la <= 0.0 ) continue;
			const double ax = ( A.x1 - A.x0 ) / la, ay = ( A.y1 - A.y0 ) / la;
			for ( size_t j = i + 1; j < lines.size() && !joined; ++j )
			{
				const RoofLine& B = lines[j];
				if ( B.kind != A.kind ) continue;
				const double lb = std::hypot( B.x1 - B.x0, B.y1 - B.y0 );
				if ( lb <= 0.0 ) continue;
				const double bx = ( B.x1 - B.x0 ) / lb, by = ( B.y1 - B.y0 ) / lb;
				if ( std::fabs( ax * by - ay * bx ) > sin5 ) continue;
				const double off0 = std::fabs( ( B.x0 - A.x0 ) * ( -ay ) + ( B.y0 - A.y0 ) * ax );
				const double off1 = std::fabs( ( B.x1 - A.x0 ) * ( -ay ) + ( B.y1 - A.y0 ) * ax );
				if ( off0 > 0.3 * m || off1 > 0.3 * m ) continue;
				const double tb0 = ( B.x0 - A.x0 ) * ax + ( B.y0 - A.y0 ) * ay, tb1 = ( B.x1 - A.x0 ) * ax + ( B.y1 - A.y0 ) * ay;
				const double gap = std::max( std::min( tb0, tb1 ) - la, -std::max( tb0, tb1 ) );
				if ( gap > 3.0 * m ) continue;
				// the ends furthest apart along it
				struct End { double t, x, y, z; };
				const End ends[4] = { { 0.0, A.x0, A.y0, A.z0 }, { la, A.x1, A.y1, A.z1 }, { tb0, B.x0, B.y0, B.z0 }, { tb1, B.x1, B.y1, B.z1 } };
				const End* lo = &ends[0];
				const End* hi = &ends[0];
				for ( const End& e : ends ) { if ( e.t < lo->t ) lo = &e; if ( e.t > hi->t ) hi = &e; }
				RoofLine J = A;
				J.x0 = lo->x; J.y0 = lo->y; J.z0 = lo->z;
				J.x1 = hi->x; J.y1 = hi->y; J.z1 = hi->z;
				A = J;
				lines.erase( lines.begin() + static_cast<long>( j ) );
				joined = true;
			}
		}
	}
	// ---- one line a fold: the same fold found twice (two lines of a kind within 4 degrees, the middle of the shorter
	// within 40 cm of the longer, alongside it) keeps the longer
	{
		const double sin4 = std::sin( 4.0 * pi / 180.0 );
		std::vector<unsigned char> drop( lines.size(), 0 );
		for ( size_t i = 0; i < lines.size(); ++i )
		{
			for ( size_t j = 0; j < lines.size(); ++j )
			{
				if ( i == j || drop[i] || drop[j] || lines[i].kind != lines[j].kind || lines[i].kind == RoofLine::Step ) continue;
				const RoofLine& A = lines[i];
				const RoofLine& B = lines[j];
				const double la = std::hypot( A.x1 - A.x0, A.y1 - A.y0 ), lb = std::hypot( B.x1 - B.x0, B.y1 - B.y0 );
				if ( la < lb || la <= 0.0 || lb <= 0.0 ) continue; // (A the longer)
				const double ax = ( A.x1 - A.x0 ) / la, ay = ( A.y1 - A.y0 ) / la;
				if ( std::fabs( ax * ( B.y1 - B.y0 ) - ay * ( B.x1 - B.x0 ) ) / lb > sin4 ) continue;
				const double mx = 0.5 * ( B.x0 + B.x1 ) - A.x0, my = 0.5 * ( B.y0 + B.y1 ) - A.y0;
				const double t = mx * ax + my * ay;
				if ( t < 0.0 || t > la || std::fabs( mx * ( -ay ) + my * ax ) > 0.4 * m ) continue;
				drop[j] = 1;
			}
		}
		size_t kept = 0;
		for ( size_t i = 0; i < lines.size(); ++i ) if ( !drop[i] ) lines[kept++] = lines[i];
		lines.resize( kept );
	}
	// ---- folds that all run to one point - the pleats of a cone, a tent or a bell roof, a pyramid's hips - meet there,
	// at the roof's top (the point nearest all of them; 8 lines or more within a metre of it, all round it)
	bool regularCone = false;                             // a pleated cone, its folds read off the roof all round it
	std::vector<unsigned char> atApex( lines.size(), 0 ); // 1: the line's first end is the top, 2: its second
	std::vector<double> foldEnd( lines.size(), 0.0 );     // how far from the top the fold itself was seen to end
	{
		std::vector<size_t> use;
		for ( size_t i = 0; i < lines.size(); ++i )
			if ( lines[i].kind != RoofLine::Step && std::hypot( lines[i].x1 - lines[i].x0, lines[i].y1 - lines[i].y0 ) >= 3.0 * m ) use.push_back( i );
		auto nearest = [&]( const std::vector<size_t>& set, double& px, double& py ) -> bool
		{
			double a11 = 0, a12 = 0, a22 = 0, b1 = 0, b2 = 0;
			for ( size_t i : set )
			{
				const RoofLine& L = lines[i];
				const double len = std::hypot( L.x1 - L.x0, L.y1 - L.y0 );
				const double nx = -( L.y1 - L.y0 ) / len, ny = ( L.x1 - L.x0 ) / len;
				const double c = nx * L.x0 + ny * L.y0;
				a11 += nx * nx; a12 += nx * ny; a22 += ny * ny; b1 += nx * c; b2 += ny * c;
			}
			const double det = a11 * a22 - a12 * a12;
			if ( det <= 1e-6 * std::max( 1.0, a11 * a22 ) ) return false;
			px = ( b1 * a22 - b2 * a12 ) / det;
			py = ( b2 * a11 - b1 * a12 ) / det;
			return true;
		};
		auto offLine = [&]( const RoofLine& L, double px, double py )
		{
			const double len = std::hypot( L.x1 - L.x0, L.y1 - L.y0 );
			return std::fabs( ( px - L.x0 ) * ( L.y1 - L.y0 ) - ( py - L.y0 ) * ( L.x1 - L.x0 ) ) / len;
		};
		double px = 0.0, py = 0.0;
		std::vector<size_t> meet = use;
		bool found = use.size() >= 8;
		for ( int pass = 0; pass < 3 && found; ++pass )
		{
			found = nearest( meet, px, py );
			if ( !found ) break;
			std::vector<size_t> next;
			for ( size_t i : use ) if ( offLine( lines[i], px, py ) <= 1.0 * m ) next.push_back( i );
			meet.swap( next );
			found = meet.size() >= 8;
		}
		if ( found )
		{
			// all round it (the far ends' directions do not cancel out), and on the roof
			double sx = 0.0, sy = 0.0;
			for ( size_t i : meet )
			{
				const RoofLine& L = lines[i];
				const bool firstNear = std::hypot( L.x0 - px, L.y0 - py ) < std::hypot( L.x1 - px, L.y1 - py );
				const double fx = ( firstNear ? L.x1 : L.x0 ) - px, fy = ( firstNear ? L.y1 : L.y0 ) - py, fl = std::hypot( fx, fy );
				if ( fl > 0.0 ) { sx += fx / fl; sy += fy / fl; }
			}
			const long long ci = cellIndex( px, py );
			found = std::hypot( sx, sy ) < 0.5 * meet.size() && ci >= 0 && inside[static_cast<size_t>( ci )];
		}
		if ( found )
		{
			for ( size_t i : meet )
			{
				RoofLine& L = lines[i];
				const double d0 = std::hypot( L.x0 - px, L.y0 - py ), d1 = std::hypot( L.x1 - px, L.y1 - py );
				const double nearD = std::min( d0, d1 ), farD = std::max( d0, d1 );
				if ( nearD > std::max( 3.0 * m, 0.5 * farD ) ) continue; // (a fold out on the roof's edge, short of the top)
				foldEnd[i] = nearD;
				if ( d0 <= d1 ) { L.x0 = px; L.y0 = py; atApex[i] = 1; }
				else            { L.x1 = px; L.y1 = py; atApex[i] = 2; }
			}
			// two of a kind leaving the top within 4 degrees of each other are one fold (the DUN's 36 pleats came out as 38)
			std::vector<unsigned char> drop( lines.size(), 0 );
			auto heading = [&]( size_t i )
			{
				const RoofLine& L = lines[i];
				return atApex[i] == 1 ? std::atan2( L.y1 - L.y0, L.x1 - L.x0 ) : std::atan2( L.y0 - L.y1, L.x0 - L.x1 );
			};
			for ( size_t i = 0; i < lines.size(); ++i )
				for ( size_t j = i + 1; j < lines.size() && !drop[i]; ++j )
				{
					if ( !atApex[i] || !atApex[j] || drop[j] || lines[i].kind != lines[j].kind ) continue;
					if ( std::fabs( std::remainder( heading( i ) - heading( j ), 2.0 * pi ) ) > 4.0 * pi / 180.0 ) continue;
					const double li = std::hypot( lines[i].x1 - lines[i].x0, lines[i].y1 - lines[i].y0 );
					const double lj = std::hypot( lines[j].x1 - lines[j].x0, lines[j].y1 - lines[j].y0 );
					drop[li >= lj ? j : i] = 1;
				}
			// a piece of a fold that points at the top (within a metre) but did not reach it, lying on a fold already drawn to
			// the top (both its ends within 60 cm of it, alongside it), is that fold again (the pyramids round the DUN's star
			// point at the top too, off its folds: they stay)
			auto offSegment = [&]( const RoofLine& S, double qx, double qy )
			{
				const double vx = S.x1 - S.x0, vy = S.y1 - S.y0, l2 = vx * vx + vy * vy;
				const double t = l2 > 0.0 ? ( ( qx - S.x0 ) * vx + ( qy - S.y0 ) * vy ) / l2 : -1.0;
				if ( t < 0.0 || t > 1.0 ) return std::numeric_limits<double>::max();
				return std::fabs( ( qx - S.x0 ) * vy - ( qy - S.y0 ) * vx ) / std::sqrt( l2 );
			};
			// a "step" running along the folds (within 20 degrees of the way to the top), where they reach, is the side of a
			// deep pleat (six of them on the DUN's golden roof)
			{
				std::vector<double> reach;
				for ( size_t j = 0; j < lines.size(); ++j )
					if ( atApex[j] ) reach.push_back( std::hypot( lines[j].x1 - lines[j].x0, lines[j].y1 - lines[j].y0 ) );
				std::nth_element( reach.begin(), reach.begin() + static_cast<long>( reach.size() / 2 ), reach.end() );
				const double folded = reach.empty() ? 0.0 : 0.9 * reach[reach.size() / 2];
				for ( size_t i = 0; i < lines.size(); ++i )
				{
					const RoofLine& L = lines[i];
					if ( L.kind != RoofLine::Step ) continue;
					const double mx = 0.5 * ( L.x0 + L.x1 ) - px, my = 0.5 * ( L.y0 + L.y1 ) - py;
					const double r = std::hypot( mx, my ), len = std::hypot( L.x1 - L.x0, L.y1 - L.y0 );
					if ( r <= 0.0 || len <= 0.0 || r > folded ) continue;
					const double c = std::fabs( ( L.x1 - L.x0 ) * mx + ( L.y1 - L.y0 ) * my ) / ( len * r );
					if ( c >= std::cos( 20.0 * pi / 180.0 ) ) drop[i] = 1;
				}
			}
			for ( size_t i = 0; i < lines.size(); ++i )
			{
				if ( atApex[i] || drop[i] || lines[i].kind == RoofLine::Step ) continue;
				const RoofLine& L = lines[i];
				if ( offLine( L, px, py ) > 1.0 * m ) continue;
				for ( size_t j = 0; j < lines.size() && !drop[i]; ++j )
					if ( atApex[j] && !drop[j] && offSegment( lines[j], L.x0, L.y0 ) <= 0.6 * m && offSegment( lines[j], L.x1, L.y1 ) <= 0.6 * m )
						drop[i] = 1;
			}
			size_t kept = 0;
			for ( size_t i = 0; i < lines.size(); ++i )
			{
				if ( drop[i] ) continue;
				lines[kept] = lines[i];
				atApex[kept] = atApex[i];
				foldEnd[kept] = foldEnd[i];
				++kept;
			}
			lines.resize( kept );
			atApex.resize( kept );
			foldEnd.resize( kept );
			// on the cone itself (within 90 % of how far its folds reach) only lines that run towards its top stay: the
			// others cross the pleats (kch_cbd.1's assembly hall: 212 lines, many across its roof)
			std::vector<double> reach;
			for ( size_t i = 0; i < lines.size(); ++i )
				if ( atApex[i] ) reach.push_back( std::hypot( lines[i].x1 - lines[i].x0, lines[i].y1 - lines[i].y0 ) );
			if ( reach.size() >= 8 )
			{
				std::nth_element( reach.begin(), reach.begin() + static_cast<long>( reach.size() / 2 ), reach.end() );
				const double cone = 0.9 * reach[reach.size() / 2];
				std::vector<RoofLine> keptLines;
				std::vector<unsigned char> keptApex;
				std::vector<double> keptEnd;
				for ( size_t i = 0; i < lines.size(); ++i )
				{
					const RoofLine& L = lines[i];
					bool keep = atApex[i] != 0;
					if ( !keep )
					{
						const double d0 = std::hypot( L.x0 - px, L.y0 - py ), d1 = std::hypot( L.x1 - px, L.y1 - py );
						const double mx = 0.5 * ( L.x0 + L.x1 ) - px, my = 0.5 * ( L.y0 + L.y1 ) - py, r = std::hypot( mx, my );
						const double len = std::hypot( L.x1 - L.x0, L.y1 - L.y0 );
						const bool onCone = std::max( d0, d1 ) < cone;
						const bool radial = r > 0.0 && len > 0.0 && std::fabs( ( L.x1 - L.x0 ) * mx + ( L.y1 - L.y0 ) * my ) / ( len * r ) >= std::cos( 15.0 * pi / 180.0 );
						keep = !onCone || radial;
					}
					if ( !keep ) continue;
					keptLines.push_back( L );
					keptApex.push_back( atApex[i] );
					keptEnd.push_back( foldEnd[i] );
				}
				lines.swap( keptLines );
				atApex.swap( keptApex );
				foldEnd.swap( keptEnd );
				// the cone's folds read off the roof itself, all round it, in place of those found one by one
				std::vector<RoofLine> model;
				std::vector<double> starts;
				// (how far the cone reaches: its longer folds - on a poor scan most of them stop short; kch_cbd.1's 40 m cone
				// came out 28 m from the typical one)
				std::vector<double> sorted = reach;
				std::sort( sorted.begin(), sorted.end() );
				const double far = std::max( cone / 0.9, sorted[static_cast<size_t>( 0.8 * ( sorted.size() - 1 ) )] );
				if ( coneFolds( z, W, H, x0, y0, cell, m, px, py, far, model, starts, &regularCone ) )
				{
					std::vector<RoofLine> nl;
					std::vector<unsigned char> na;
					std::vector<double> ne;
					for ( size_t i = 0; i < lines.size(); ++i )
					{
						const RoofLine& L = lines[i];
						const bool onCone = std::max( std::hypot( L.x0 - px, L.y0 - py ), std::hypot( L.x1 - px, L.y1 - py ) ) < cone;
						if ( atApex[i] || onCone ) continue;
						nl.push_back( L );
						na.push_back( 0 );
						ne.push_back( foldEnd[i] );
					}
					for ( size_t k = 0; k < model.size(); ++k )
					{
						nl.push_back( model[k] );
						na.push_back( 1 ); // (its first end is the top)
						ne.push_back( starts[k] );
					}
					lines.swap( nl );
					atApex.swap( na );
					foldEnd.swap( ne );
				}
			}
		}
	}
	// ---- one frame: the lines meeting each other and the outline (the folds at the top stay there)
	{
		std::vector<unsigned char> fixedEnd( 2 * lines.size(), 0 );
		for ( size_t i = 0; i < lines.size(); ++i )
			if ( atApex[i] ) fixedEnd[2 * i + ( atApex[i] == 1 ? 0 : 1 )] = 1;
		const std::vector<size_t> kept = tidyRoofLines( lines, outlineIn, m, fixedEnd );
		std::vector<unsigned char> a2;
		std::vector<double> f2;
		for ( size_t k : kept ) { a2.push_back( atApex[k] ); f2.push_back( foldEnd[k] ); }
		atApex.swap( a2 );
		foldEnd.swap( f2 );
	}
	// ---- each fold laid on the roof: its height every half metre along it (the highest of the cells round it on a
	// ridge or a hip, the lowest in a valley), spikes taken out; a curved roof's fold curves with it, a straight one stays
	// a straight line (within 5 cm). At the top of a cone the spire or the lantern standing on it is left out: past a jump
	// of 60 cm the fold goes on as it was going. The folds meeting at the top meet at one height there
	{
		std::vector<double> apexZ;
		std::vector<std::vector<double>> profiles( lines.size() );
		const double sampleLen = std::max( 0.5 * m, cell );
		for ( size_t i = 0; i < lines.size(); ++i )
		{
			RoofLine& L = lines[i];
			if ( L.kind == RoofLine::Step ) continue;
			// from the end away from the top, so that the spire comes last
			const bool reverse = atApex[i] == 1;
			const double sx = reverse ? L.x1 : L.x0, sy = reverse ? L.y1 : L.y0, ex = reverse ? L.x0 : L.x1, ey = reverse ? L.y0 : L.y1;
			const double len = std::hypot( ex - sx, ey - sy );
			const int ns = std::max( 2, static_cast<int>( std::ceil( len / sampleLen ) ) + 1 );
			const int mode = L.kind == RoofLine::Valley ? -1 : 1;
			std::vector<double> zs( static_cast<size_t>( ns ), std::numeric_limits<double>::quiet_NaN() );
			for ( int k = 0; k < ns; ++k )
			{
				const double t = static_cast<double>( k ) / ( ns - 1 );
				zs[static_cast<size_t>( k )] = zNear( sx + t * ( ex - sx ), sy + t * ( ey - sy ), mode );
			}
			// gaps from the neighbours, then a median of 5 against the speckle
			for ( int k = 0; k < ns; ++k )
				if ( std::isnan( zs[static_cast<size_t>( k )] ) )
				{
					for ( int r = 1; r < ns; ++r )
					{
						if ( k - r >= 0 && !std::isnan( zs[static_cast<size_t>( k - r )] ) ) { zs[static_cast<size_t>( k )] = zs[static_cast<size_t>( k - r )]; break; }
						if ( k + r < ns && !std::isnan( zs[static_cast<size_t>( k + r )] ) ) { zs[static_cast<size_t>( k )] = zs[static_cast<size_t>( k + r )]; break; }
					}
				}
			if ( std::isnan( zs[0] ) ) continue;
			std::vector<double> med( zs );
			for ( int k = 2; k + 2 < ns; ++k )
			{
				double w[5] = { zs[static_cast<size_t>( k - 2 )], zs[static_cast<size_t>( k - 1 )], zs[static_cast<size_t>( k )], zs[static_cast<size_t>( k + 1 )], zs[static_cast<size_t>( k + 2 )] };
				std::nth_element( w, w + 2, w + 5 );
				med[static_cast<size_t>( k )] = w[2];
			}
			zs.swap( med );
			// from where the fold was last seen to the top it goes on as it was going (over the lantern or the spire's foot,
			// where it was not seen: draped there, it climbed the Sarawak assembly hall's spire to 138 m)
			if ( atApex[i] && foldEnd[i] > 0.0 )
			{
				int k0 = ns;
				for ( int k = 0; k < ns; ++k )
					if ( ( 1.0 - static_cast<double>( k ) / ( ns - 1 ) ) * len < foldEnd[i] ) { k0 = k; break; }
				if ( k0 >= 5 && k0 < ns )
				{
					const double slope = ( zs[static_cast<size_t>( k0 - 1 )] - zs[static_cast<size_t>( k0 - 5 )] ) / 4.0;
					for ( int q = k0; q < ns; ++q ) zs[static_cast<size_t>( q )] = zs[static_cast<size_t>( q - 1 )] + slope;
				}
			}
			// a jump past what the fold was doing: something standing on the roof - the fold goes on straight
			for ( int k = 4; k < ns; ++k )
			{
				const double slope = ( zs[static_cast<size_t>( k - 1 )] - zs[static_cast<size_t>( k - 4 )] ) / 3.0;
				const double expect = zs[static_cast<size_t>( k - 1 )] + slope;
				if ( std::fabs( zs[static_cast<size_t>( k )] - expect ) > 0.6 * m )
				{
					for ( int q = k; q < ns; ++q ) zs[static_cast<size_t>( q )] = zs[static_cast<size_t>( q - 1 )] + slope;
					break;
				}
			}
			if ( atApex[i] ) apexZ.push_back( zs.back() );
			profiles[i] = zs;
			// back in the line's own order
			if ( reverse ) std::reverse( profiles[i].begin(), profiles[i].end() );
		}
		double topZ = std::numeric_limits<double>::quiet_NaN();
		if ( !apexZ.empty() )
		{
			std::nth_element( apexZ.begin(), apexZ.begin() + static_cast<long>( apexZ.size() / 2 ), apexZ.end() );
			topZ = apexZ[apexZ.size() / 2];
		}
		for ( size_t i = 0; i < lines.size(); ++i )
		{
			std::vector<double>& zs = profiles[i];
			if ( zs.size() < 2 ) continue;
			RoofLine& L = lines[i];
			// the top: one height for all the folds meeting there, the last 2 m eased onto it
			if ( atApex[i] && !std::isnan( topZ ) )
			{
				const bool first = atApex[i] == 1;
				const size_t ns = zs.size();
				const double shift = topZ - ( first ? zs.front() : zs.back() );
				const double easeLen = 2.0 * m;
				const double len = std::hypot( L.x1 - L.x0, L.y1 - L.y0 );
				for ( size_t k = 0; k < ns; ++k )
				{
					const double fromTop = ( first ? static_cast<double>( k ) : static_cast<double>( ns - 1 - k ) ) / ( ns - 1 ) * len;
					if ( fromTop < easeLen ) zs[k] += shift * ( 1.0 - fromTop / easeLen );
				}
			}
			// the fold's points, then only those that bend it by 5 cm or more
			const size_t ns = zs.size();
			std::vector<unsigned char> keep( ns, 0 );
			keep.front() = keep.back() = 1;
			std::vector<std::pair<size_t, size_t>> stack = { { 0, ns - 1 } };
			while ( !stack.empty() )
			{
				const std::pair<size_t, size_t> s = stack.back();
				stack.pop_back();
				if ( s.second <= s.first + 1 ) continue;
				double worst = 0.0;
				size_t at = s.first;
				for ( size_t k = s.first + 1; k < s.second; ++k )
				{
					const double f = static_cast<double>( k - s.first ) / static_cast<double>( s.second - s.first );
					const double dev = std::fabs( zs[k] - ( zs[s.first] + f * ( zs[s.second] - zs[s.first] ) ) );
					if ( dev > worst ) { worst = dev; at = k; }
				}
				if ( worst >= 0.05 * m )
				{
					keep[at] = 1;
					stack.push_back( { s.first, at } );
					stack.push_back( { at, s.second } );
				}
			}
			L.path.clear();
			for ( size_t k = 0; k < ns; ++k )
			{
				if ( !keep[k] ) continue;
				const double t = static_cast<double>( k ) / ( ns - 1 );
				L.path.push_back( L.x0 + t * ( L.x1 - L.x0 ) );
				L.path.push_back( L.y0 + t * ( L.y1 - L.y0 ) );
				L.path.push_back( zs[k] );
			}
			if ( L.path.size() <= 6 ) L.path.clear(); // (straight: its two ends)
			L.z0 = zs.front();
			L.z1 = zs.back();
		}
	}
	// ---- no point of a line above the roof measured within a metre of it, or under it (20 cm either way): a fold carried
	// on at its slope over a lantern climbed to 183 m on a roof whose spire stops at 129 (kch_cbd.1)
	{
		const int rr = std::max( 1, static_cast<int>( std::lround( 1.0 * m / cell ) ) );
		auto clampHere = [&]( double px, double py, double& pz )
		{
			const int gx = static_cast<int>( std::floor( ( px - x0 ) / cell ) ), gy = static_cast<int>( std::floor( ( py - y0 ) / cell ) );
			double lo = std::numeric_limits<double>::max(), hi = -lo;
			for ( int dy = -rr; dy <= rr; ++dy )
				for ( int dx = -rr; dx <= rr; ++dx )
				{
					const int xx = gx + dx, yy = gy + dy;
					if ( xx < 0 || yy < 0 || xx >= W || yy >= H ) continue;
					const float zz = z[static_cast<size_t>( yy ) * W + xx];
					if ( std::isnan( zz ) ) continue;
					lo = std::min( lo, static_cast<double>( zz ) );
					hi = std::max( hi, static_cast<double>( zz ) );
				}
			if ( hi >= lo ) pz = std::max( lo - 0.2 * m, std::min( hi + 0.2 * m, pz ) );
		};
		for ( RoofLine& L : lines )
		{
			clampHere( L.x0, L.y0, L.z0 );
			clampHere( L.x1, L.y1, L.z1 );
			for ( size_t q = 0; q + 2 < L.path.size(); q += 3 ) clampHere( L.path[q], L.path[q + 1], L.path[q + 2] );
		}
	}
	// ---- lines that meet meet in 3D too: the ends at one point take one height (their mean)
	{
		std::vector<unsigned char> done( 2 * lines.size(), 0 );
		for ( size_t a = 0; a < 2 * lines.size(); ++a )
		{
			if ( done[a] ) continue;
			const double ax = a % 2 ? lines[a / 2].x1 : lines[a / 2].x0, ay = a % 2 ? lines[a / 2].y1 : lines[a / 2].y0;
			std::vector<size_t> same;
			double zsum = 0.0;
			for ( size_t b = a; b < 2 * lines.size(); ++b )
			{
				const RoofLine& B = lines[b / 2];
				if ( done[b] || std::hypot( ( b % 2 ? B.x1 : B.x0 ) - ax, ( b % 2 ? B.y1 : B.y0 ) - ay ) > 0.05 * m ) continue;
				same.push_back( b );
				zsum += b % 2 ? B.z1 : B.z0;
			}
			for ( size_t b : same ) done[b] = 1;
			if ( same.size() < 2 ) continue;
			const double z = zsum / same.size();
			for ( size_t b : same )
			{
				RoofLine& B = lines[b / 2];
				if ( b % 2 ) { B.z1 = z; if ( B.path.size() >= 6 ) B.path.back() = z; }
				else         { B.z0 = z; if ( B.path.size() >= 6 ) B.path[2] = z; }
			}
		}
	}
	// ---- a roof made of planes is drawn as its roof plan instead - one closed frame (the folds found one by one came out
	// as loose pieces on ordinary roofs). A pyramid is planes too (kch_cbd.1's eight-pointed star); a pleated cone or bell
	// roof - its folds even all round it (the Sarawak assembly hall: 18 ridges, 99 % in step) - keeps its folds
	if ( !regularCone )
	{
		std::vector<RoofLine> plan;
		if ( roofPlan( z, inside, W, H, x0, y0, cell, m, outlineIn, plan ) ) lines.swap( plan );
	}
	for ( RoofLine& L : lines )
	{
		if ( L.kind == RoofLine::Ridge || L.kind == RoofLine::Hip )
		{
			const double slope = std::fabs( L.z1 - L.z0 ) / std::max( 1e-9, std::hypot( L.x1 - L.x0, L.y1 - L.y0 ) );
			L.kind = slope < std::tan( 6.0 * pi / 180.0 ) ? RoofLine::Ridge : RoofLine::Hip;
		}
		if ( stats )
		{
			switch ( L.kind )
			{
				case RoofLine::Ridge: ++stats->ridges; break;
				case RoofLine::Hip: ++stats->hips; break;
				case RoofLine::Valley: ++stats->valleys; break;
				default: ++stats->steps; break;
			}
		}
	}
	return lines;
}



// ---------------------------------------------------------------------------
// The columns and posts in front of a building: the piers of a five-foot way or an arcade, the posts of a porch or a
// carport, the columns under an overhang. Seen from the street (or the air, at the edge), each is a narrow stack of
// points standing straight from the ground up to whatever it holds. Interior columns are left out: only those
// between the ground-floor walls ('bottom', when known) and the outline, or within 'frontDepth' of the outline.
// ---------------------------------------------------------------------------
namespace
{
	bool insideRing( const Ring& ring, double x, double y )
	{
		bool in = false;
		const size_t n = ring.size();
		for ( size_t i = 0, j = n - 1; i < n; j = i++ )
		{
			const Point& a = ring[i];
			const Point& b = ring[j];
			if ( ( ( a.y > y ) != ( b.y > y ) ) && ( x < ( b.x - a.x ) * ( y - a.y ) / ( b.y - a.y ) + a.x ) ) in = !in;
		}
		return in;
	}

	double distanceToRingEdge( const Ring& ring, double x, double y )
	{
		double best = std::numeric_limits<double>::max();
		const size_t n = ring.size();
		for ( size_t i = 0; i < n; ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % n];
			const double dx = b.x - a.x, dy = b.y - a.y;
			const double len2 = dx * dx + dy * dy;
			double t = len2 > 0.0 ? ( ( x - a.x ) * dx + ( y - a.y ) * dy ) / len2 : 0.0;
			t = std::max( 0.0, std::min( 1.0, t ) );
			best = std::min( best, std::hypot( x - ( a.x + t * dx ), y - ( a.y + t * dy ) ) );
		}
		return best;
	}

	int popcount16( unsigned v )
	{
		int c = 0;
		for ( ; v; v &= v - 1 ) ++c;
		return c;
	}
}

#ifdef COLUMNS_DEBUG
#define COLUMN_REJECT( why ) fprintf( stderr, "REJECT %-12s at %.2f %.2f  size %.2f x %.2f  cells %zu\n", why, cx, cy, length, width, part.size() )
#else
#define COLUMN_REJECT( why )
#endif
std::vector<Column> FindColumns( const std::vector<ColumnPoint>& points, const Ring& outline, const Ring* bottom, double theta,
                                 const ColumnParams& p, ColumnStats* stats )
{
	std::vector<Column> found;
	if ( points.empty() || outline.size() < 3 ) return found;
	const double m      = p.unit > 0.0 ? p.unit : 1.0;
	const int    nSl    = std::max( 4, std::min( 16, p.slices ) );
	const double lo     = p.low * m, hi = p.high * m;
	const double slH    = ( hi - lo ) / nSl;

	// ---- the grid: a bit set of the height slices each cell has points in ----
	double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = -x0, y1 = -x0;
	for ( const ColumnPoint& q : points )
	{
		if ( q.h < lo || q.h >= hi ) continue;
		x0 = std::min( x0, q.x ); y0 = std::min( y0, q.y ); x1 = std::max( x1, q.x ); y1 = std::max( y1, q.y );
	}
	if ( x1 < x0 ) return found;
	double cell = p.cell * m;
	// a very large building: a coarser grid (memory)
	while ( ( ( x1 - x0 ) / cell + 3 ) * ( ( y1 - y0 ) / cell + 3 ) > 40.0e6 ) cell *= 2.0;
	x0 -= 2.0 * cell; y0 -= 2.0 * cell;
	const int cols = static_cast<int>( ( x1 - x0 ) / cell ) + 3;
	const int rows = static_cast<int>( ( y1 - y0 ) / cell ) + 3;
	const size_t cells = static_cast<size_t>( cols ) * rows;
	std::vector<unsigned short> bits( cells, 0 );
	auto cellOf = [&]( double x, double y ) -> long long
	{
		const int cx = static_cast<int>( ( x - x0 ) / cell ), cy = static_cast<int>( ( y - y0 ) / cell );
		if ( cx < 0 || cy < 0 || cx >= cols || cy >= rows ) return -1;
		return static_cast<long long>( cy ) * cols + cx;
	};
	for ( const ColumnPoint& q : points )
	{
		if ( q.h < lo || q.h >= hi ) continue;
		const long long c = cellOf( q.x, q.y );
		if ( c < 0 ) continue;
		const int s = std::min( nSl - 1, static_cast<int>( ( q.h - lo ) / slH ) );
		bits[static_cast<size_t>( c )] |= static_cast<unsigned short>( 1u << s );
	}
	// a face is sparse: a slice counts in a cell when a point is in it or in a cell next to it
	std::vector<unsigned short> near( cells, 0 );
	for ( int y = 1; y + 1 < rows; ++y )
		for ( int x = 1; x + 1 < cols; ++x )
		{
			unsigned v = 0;
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx ) v |= bits[static_cast<size_t>( y + dy ) * cols + x + dx];
			near[static_cast<size_t>( y ) * cols + x] = static_cast<unsigned short>( v );
		}
	// standing: most slices filled, from near the ground to the top of the band
	const unsigned bottomBits = 3u, topBits = ( 3u << ( nSl - 2 ) );
	const int need = static_cast<int>( std::ceil( p.fill * nSl ) );
	std::vector<unsigned char> standing( cells, 0 );
	for ( size_t c = 0; c < cells; ++c )
	{
		const unsigned v = near[c];
		if ( bits[c] && popcount16( v ) >= need && ( v & bottomBits ) && ( v & topBits ) ) standing[c] = 1;
	}

	// the points in buckets of about half a metre, for the look round each candidate
	const double bucket = std::max( cell, 0.5 * m );
	const int bCols = static_cast<int>( ( x1 - x0 ) / bucket ) + 3, bRows = static_cast<int>( ( y1 - y0 ) / bucket ) + 3;
	std::vector<std::vector<unsigned>> buckets( static_cast<size_t>( bCols ) * bRows );
	for ( size_t i = 0; i < points.size(); ++i )
	{
		const int bx = static_cast<int>( ( points[i].x - x0 ) / bucket ), by = static_cast<int>( ( points[i].y - y0 ) / bucket );
		if ( bx < 0 || by < 0 || bx >= bCols || by >= bRows ) continue;
		buckets[static_cast<size_t>( by ) * bCols + bx].push_back( static_cast<unsigned>( i ) );
	}

	// ---- the standing parts, one by one ----
	std::vector<int> label( cells, 0 );
	std::vector<size_t> stack, part;
	int labels = 0;
	const int ringIn  = static_cast<int>( std::ceil( p.ringIn * m / cell ) );
	const int ringOut = static_cast<int>( std::ceil( p.ringOut * m / cell ) );
	for ( size_t s0 = 0; s0 < cells; ++s0 )
	{
		if ( !standing[s0] || label[s0] ) continue;
		++labels;
		part.clear();
		stack.assign( 1, s0 );
		label[s0] = labels;
		while ( !stack.empty() )
		{
			const size_t c = stack.back();
			stack.pop_back();
			part.push_back( c );
			const int x = static_cast<int>( c % cols ), y = static_cast<int>( c / cols );
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int nx = x + dx, ny = y + dy;
					if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
					const size_t d = static_cast<size_t>( ny ) * cols + nx;
					if ( standing[d] && !label[d] ) { label[d] = labels; stack.push_back( d ); }
				}
		}
		if ( stats ) ++stats->candidates;
		// size: the smallest rectangle round its cells
		Ring cellPts;
		int bx0 = cols, by0 = rows, bx1 = -1, by1 = -1;
		double sx = 0.0, sy = 0.0;
		for ( size_t c : part )
		{
			const int x = static_cast<int>( c % cols ), y = static_cast<int>( c / cols );
			bx0 = std::min( bx0, x ); by0 = std::min( by0, y ); bx1 = std::max( bx1, x ); by1 = std::max( by1, y );
			const double px = x0 + ( x + 0.5 ) * cell, py = y0 + ( y + 0.5 ) * cell;
			sx += px; sy += py;
			for ( int k = 0; k < 4; ++k ) cellPts.push_back( { px + ( ( k & 1 ) ? 0.5 : -0.5 ) * cell, py + ( ( k & 2 ) ? 0.5 : -0.5 ) * cell } );
		}
		const double cx = sx / part.size(), cy = sy / part.size();
		double length = ( bx1 - bx0 + 1 ) * cell, width = ( by1 - by0 + 1 ) * cell;
		if ( length > 2.0 * p.maxSize * m || width > 2.0 * p.maxSize * m ) { COLUMN_REJECT( "too big" ); if ( stats ) ++stats->tooBig; continue; }
		Ring rect;
		if ( minimumRectangle( cellPts, rect, length, width ) <= 0.0 ) continue;
		if ( length > p.maxSize * m ) { COLUMN_REJECT( "too big" ); if ( stats ) ++stats->tooBig; continue; }
		if ( length < p.minSize * m ) { COLUMN_REJECT( "too small" ); if ( stats ) ++stats->tooSmall; continue; }

		// in front of the building: not inside the ground-floor walls, and near the outline
		const bool inOutline = insideRing( outline, cx, cy );
		const double edgeDist = distanceToRingEdge( outline, cx, cy );
		if ( !inOutline && edgeDist > p.outsideReach * m ) { COLUMN_REJECT( "outside" ); if ( stats ) ++stats->notInFront; continue; }
		if ( inOutline && edgeDist > p.frontDepth * m ) { COLUMN_REJECT( "inside" ); if ( stats ) ++stats->notInFront; continue; }
		// behind the ground-floor walls (when they stand back from the outline here): inside the building
		if ( bottom && bottom->size() >= 3 && insideRing( *bottom, cx, cy ) )
		{
			const double bottomDist = distanceToRingEdge( *bottom, cx, cy );
			if ( bottomDist > 0.3 * m && edgeDist > bottomDist + 0.5 * m )
			{
				COLUMN_REJECT( "behind walls" );
				if ( stats ) ++stats->notInFront;
				continue;
			}
		}

		// on its own: little else standing in a ring round it (not a piece of a wall, a fence or a shelf)
		{
			const int cxCell = static_cast<int>( ( cx - x0 ) / cell ), cyCell = static_cast<int>( ( cy - y0 ) / cell );
			const int half = static_cast<int>( std::ceil( 0.5 * length / cell ) );
			const int r0 = half + ringIn, r1 = half + ringOut;
			size_t inRing = 0, standingInRing = 0;
			for ( int dy = -r1; dy <= r1; ++dy )
				for ( int dx = -r1; dx <= r1; ++dx )
				{
					if ( std::max( std::abs( dx ), std::abs( dy ) ) < r0 ) continue;
					const int nx = cxCell + dx, ny = cyCell + dy;
					++inRing;
					if ( nx < 0 || ny < 0 || nx >= cols || ny >= rows ) continue;
					const size_t d = static_cast<size_t>( ny ) * cols + nx;
					if ( standing[d] && label[d] != labels ) ++standingInRing;
				}
			if ( inRing == 0 || standingInRing > p.ringShare * inRing ) { COLUMN_REJECT( "not alone" ); if ( stats ) ++stats->notAlone; continue; }
		}

		// straight up: the middle of each slice's points stays put, and something is held up above it
		std::vector<double> mx( nSl, 0.0 ), my( nSl, 0.0 );
		std::vector<int> mn( nSl, 0 );
		size_t above = 0, pointsIn = 0;
		const double reach = 0.5 * length + 0.25 * m;
		std::vector<unsigned> nearby;
		for ( int by = std::max( 0, static_cast<int>( ( cy - reach - y0 ) / bucket ) ); by <= std::min( bRows - 1, static_cast<int>( ( cy + reach - y0 ) / bucket ) ); ++by )
			for ( int bx = std::max( 0, static_cast<int>( ( cx - reach - x0 ) / bucket ) ); bx <= std::min( bCols - 1, static_cast<int>( ( cx + reach - x0 ) / bucket ) ); ++bx )
			{
				const std::vector<unsigned>& b = buckets[static_cast<size_t>( by ) * bCols + bx];
				nearby.insert( nearby.end(), b.begin(), b.end() );
			}
		for ( unsigned qi : nearby )
		{
			const ColumnPoint& q = points[qi];
			if ( std::fabs( q.x - cx ) > reach || std::fabs( q.y - cy ) > reach ) continue;
			if ( q.h >= hi )
			{
				if ( q.h < hi + p.aboveReach * m ) ++above;
				continue;
			}
			if ( q.h < lo ) continue;
			const long long c = cellOf( q.x, q.y );
			if ( c < 0 || label[static_cast<size_t>( c )] != labels ) continue;
			const int s = std::min( nSl - 1, static_cast<int>( ( q.h - lo ) / slH ) );
			mx[s] += q.x; my[s] += q.y; ++mn[s];
			++pointsIn;
		}
		double drift = 0.0;
		int slicesSeen = 0;
		for ( int s = 0; s < nSl; ++s )
		{
			if ( mn[s] < 3 ) continue;
			++slicesSeen;
			drift = std::max( drift, std::hypot( mx[s] / mn[s] - cx, my[s] / mn[s] - cy ) );
		}
		if ( slicesSeen < need || drift > std::max( p.maxDrift * m, 0.35 * length ) ) { COLUMN_REJECT( "not straight" ); if ( stats ) ++stats->notStraight; continue; }
		if ( above < p.minAbove ) { COLUMN_REJECT( "holds nothing" ); if ( stats ) ++stats->holdsNothing; continue; }

		// not a pier of a wall: the strip of wall between two windows (or at a corner, next to one) stands alone in the
		// band too - the windows beside it have few points - but along the wall it has the wall under the windows (the
		// sills, the band's lowest 0.7 m) and over them (the lintels, from 2.1 m up), within a metre or so, on two sides.
		// A five-foot way's or a porch's column has the walkway beside it: a balustrade at most, or a beam over it - not
		// both. Looked for in four directions, along the nearest wall of the outline and square to it (the user's full
		// building outline: posts drawn on the facades between the windows)
		{
			double wallAngle = theta, nearest = std::numeric_limits<double>::max();
			for ( size_t i = 0; i < outline.size(); ++i )
			{
				const Point& a = outline[i];
				const Point& b = outline[( i + 1 ) % outline.size()];
				const double dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
				if ( len2 < 9.0 * m * m ) continue;
				double t = ( ( cx - a.x ) * dx + ( cy - a.y ) * dy ) / len2;
				t = std::max( 0.0, std::min( 1.0, t ) );
				const double d = std::hypot( cx - ( a.x + t * dx ), cy - ( a.y + t * dy ) );
				if ( d < nearest ) { nearest = d; wallAngle = std::atan2( dy, dx ); }
			}
			const double ux = std::cos( wallAngle ), uy = std::sin( wallAngle ), vx = -uy, vy = ux;
			const double half = 0.5 * length, from = half + 0.25 * m, to = half + 1.25 * m, across = 0.3 * m;
			const double lowTop = lo + 0.7 * m, highFrom = 2.1 * m;
			const int    bins = 10;
			unsigned lowBits[4] = { 0, 0, 0, 0 }, highBits[4] = { 0, 0, 0, 0 };
			const double reach2 = to + across;
			for ( int by = std::max( 0, static_cast<int>( ( cy - reach2 - y0 ) / bucket ) ); by <= std::min( bRows - 1, static_cast<int>( ( cy + reach2 - y0 ) / bucket ) ); ++by )
				for ( int bx = std::max( 0, static_cast<int>( ( cx - reach2 - x0 ) / bucket ) ); bx <= std::min( bCols - 1, static_cast<int>( ( cx + reach2 - x0 ) / bucket ) ); ++bx )
					for ( unsigned qi : buckets[static_cast<size_t>( by ) * bCols + bx] )
					{
						const ColumnPoint& q = points[qi];
						if ( q.h < lo || q.h >= hi || ( q.h >= lowTop && q.h < highFrom ) ) continue;
						const double du = ( q.x - cx ) * ux + ( q.y - cy ) * uy, dv = ( q.x - cx ) * vx + ( q.y - cy ) * vy;
						int dir = -1;
						double along = 0.0;
						if ( std::fabs( dv ) <= across && std::fabs( du ) >= from && std::fabs( du ) <= to ) { dir = du > 0.0 ? 0 : 1; along = std::fabs( du ); }
						else if ( std::fabs( du ) <= across && std::fabs( dv ) >= from && std::fabs( dv ) <= to ) { dir = dv > 0.0 ? 2 : 3; along = std::fabs( dv ); }
						if ( dir < 0 ) continue;
						const int bin = std::min( bins - 1, static_cast<int>( ( along - from ) / ( ( to - from ) / bins ) ) );
						if ( q.h < lowTop ) lowBits[dir] |= 1u << bin;
						else highBits[dir] |= 1u << bin;
					}
			int wallSides = 0;
			for ( int d = 0; d < 4; ++d )
				if ( popcount16( lowBits[d] ) >= 5 && popcount16( highBits[d] ) >= 5 ) ++wallSides;
			if ( wallSides >= 2 ) { COLUMN_REJECT( "in a wall" ); if ( stats ) ++stats->inWall; continue; }
		}

		// its shape: round (a pole, a round column) or a rectangle; turned to the building when nearly square to it
		Column col;
		col.height = hi / m;
		col.points = pointsIn;
		{
			// circle through the cells (Kasa): round when the cells lie on an arc of 120 degrees or more
			double sxx = 0, syy = 0, sxy = 0, sxz = 0, syz = 0, sz = 0, n = 0, mxs = 0, mys = 0;
			for ( size_t c : part )
			{
				mxs += x0 + ( c % cols + 0.5 ) * cell; mys += y0 + ( c / cols + 0.5 ) * cell; n += 1;
			}
			mxs /= n; mys /= n;
			for ( size_t c : part )
			{
				const double u = x0 + ( c % cols + 0.5 ) * cell - mxs, v = y0 + ( c / cols + 0.5 ) * cell - mys, z = u * u + v * v;
				sxx += u * u; syy += v * v; sxy += u * v; sxz += u * z; syz += v * z; sz += z;
			}
			const double det = sxx * syy - sxy * sxy;
			bool round = false;
			if ( std::fabs( det ) > 1e-12 && part.size() >= 6 )
			{
				const double a = ( sxz * syy - syz * sxy ) / ( 2.0 * det ), b = ( syz * sxx - sxz * sxy ) / ( 2.0 * det );
				const double r = std::sqrt( a * a + b * b + sz / n );
				double rms = 0.0, minA = 10.0, maxA = -10.0;
				std::vector<double> angles;
				for ( size_t c : part )
				{
					const double u = x0 + ( c % cols + 0.5 ) * cell - mxs - a, v = y0 + ( c / cols + 0.5 ) * cell - mys - b;
					const double e = std::hypot( u, v ) - r;
					rms += e * e;
					angles.push_back( std::atan2( v, u ) );
				}
				rms = std::sqrt( rms / n );
				std::sort( angles.begin(), angles.end() );
				double gap = angles.front() + 2.0 * PI - angles.back();
				for ( size_t i = 1; i < angles.size(); ++i ) gap = std::max( gap, angles[i] - angles[i - 1] );
				const double span = 2.0 * PI - gap;
				(void)minA; (void)maxA;
				Ring hull = convexHull( cellPts );
				double hullArea = 0.0;
				for ( size_t i = 0; i < hull.size(); ++i ) hullArea += hull[i].x * hull[( i + 1 ) % hull.size()].y - hull[( i + 1 ) % hull.size()].x * hull[i].y;
				hullArea = std::fabs( hullArea ) * 0.5;
				const double fillOfRect = hullArea / std::max( 1e-9, length * width );
				if ( r >= 0.04 * m && r <= 0.6 * m && rms <= std::max( 0.6 * cell, 0.15 * r ) && span >= 2.0 * PI / 3.0 && fillOfRect < 0.86 )
				{
					round = true;
					col.round = true;
					col.width = col.depth = 2.0 * r / m;
					col.cx = mxs + a;
					col.cy = mys + b;
					col.oneSide = span < PI * 1.2;
					for ( int k = 0; k < 16; ++k )
					{
						const double t = 2.0 * PI * k / 16.0;
						col.outline.push_back( { col.cx + r * std::cos( t ), col.cy + r * std::sin( t ) } );
					}
				}
			}
			if ( !round )
			{
				// the rectangle's long side
				double ux = rect[1].x - rect[0].x, uy = rect[1].y - rect[0].y;
				double l1 = std::hypot( ux, uy );
				double vx = rect[3].x - rect[0].x, vy = rect[3].y - rect[0].y;
				double l2 = std::hypot( vx, vy );
				if ( l1 <= 0.0 || l2 <= 0.0 ) continue;
				if ( l2 > l1 ) { std::swap( ux, vx ); std::swap( uy, vy ); std::swap( l1, l2 ); }
				ux /= l1; uy /= l1;
				// square to the nearest wall of the outline
				double ang = std::atan2( uy, ux );
				{
					double nearest = std::numeric_limits<double>::max(), edgeAngle = theta;
					for ( size_t i = 0; i < outline.size(); ++i )
					{
						const Point& a = outline[i];
						const Point& b = outline[( i + 1 ) % outline.size()];
						const double dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
						if ( len2 < 9.0 * m * m ) continue; // a short jog or a cut corner says little about the direction
						double t = ( ( cx - a.x ) * dx + ( cy - a.y ) * dy ) / len2;
						t = std::max( 0.0, std::min( 1.0, t ) );
						const double d = std::hypot( cx - ( a.x + t * dx ), cy - ( a.y + t * dy ) );
						if ( d < nearest ) { nearest = d; edgeAngle = std::atan2( dy, dx ); }
					}
					// a column stands square to its building: always turned to the nearest wall (an L or a U of faces
					// seen gives a rectangle at any angle)
					double bestTurn = std::numeric_limits<double>::max(), snappedAngle = ang;
					for ( int k = -4; k <= 4; ++k )
					{
						const double t = edgeAngle + k * PI / 2.0;
						const double turn = std::fabs( std::remainder( ang - t, 2.0 * PI ) );
						if ( turn < bestTurn ) { bestTurn = turn; snappedAngle = t; }
					}
					ang = snappedAngle;
				}
				ux = std::cos( ang ); uy = std::sin( ang );
				vx = -uy; vy = ux;
				// extent along u / v from the cells
				double minU = 1e300, maxU = -1e300, minV = 1e300, maxV = -1e300;
				for ( size_t c : part )
				{
					const Point q{ x0 + ( c % cols + 0.5 ) * cell, y0 + ( c / cols + 0.5 ) * cell };
					const double u = ( q.x - cx ) * ux + ( q.y - cy ) * uy, v = ( q.x - cx ) * vx + ( q.y - cy ) * vy;
					minU = std::min( minU, u ); maxU = std::max( maxU, u ); minV = std::min( minV, v ); maxV = std::max( maxV, v );
				}
				double L = maxU - minU, W = maxV - minV;
				if ( L < W ) { std::swap( ux, vx ); std::swap( uy, vy ); vx = -vx; vy = -vy; std::swap( minU, minV ); std::swap( maxU, maxV ); std::swap( L, W ); }
				// one face seen (a thin strip): the column is taken as square, its hidden side towards the building
				if ( W < 0.45 * L )
				{
					col.oneSide = true;
					const double probe = 0.5 * L;
					const double ax = cx + vx * ( maxV + probe ), ay = cy + vy * ( maxV + probe );
					const double bx = cx + vx * ( minV - probe ), by = cy + vy * ( minV - probe );
					const double da = insideRing( outline, ax, ay ) ? distanceToRingEdge( outline, ax, ay ) : -distanceToRingEdge( outline, ax, ay );
					const double db = insideRing( outline, bx, by ) ? distanceToRingEdge( outline, bx, by ) : -distanceToRingEdge( outline, bx, by );
					if ( da >= db ) maxV = minV + L; else minV = maxV - L;
					W = L;
				}
				auto at = [&]( double u, double v ) { return Point{ cx + u * ux + v * vx, cy + u * uy + v * vy }; };
				col.outline = { at( minU, minV ), at( maxU, minV ), at( maxU, maxV ), at( minU, maxV ) };
				if ( SignedArea( col.outline ) < 0.0 ) std::reverse( col.outline.begin(), col.outline.end() );
				col.width = L / m;
				col.depth = W / m;
				col.cx = cx + 0.5 * ( minU + maxU ) * ux + 0.5 * ( minV + maxV ) * vx;
				col.cy = cy + 0.5 * ( minU + maxU ) * uy + 0.5 * ( minV + maxV ) * vy;
			}
		}
		// its top (for drawing it in 3D): up to what it holds - where the points spread out round it (a beam, the ceiling
		// of a five-foot way, the floor above) - else as high as its own points go on without a gap of half a metre; looked
		// for from half a metre under the band's top up to 'aboveReach' over it
		{
			const double binH  = 0.1 * m;
			const int    nBins = std::max( 1, static_cast<int>( std::ceil( ( hi - lo + p.aboveReach * m ) / binH ) ) );
			std::vector<double> own( nBins, 0.0 ), around( nBins, 0.0 );
			const double half  = 0.5 * std::max( col.width, col.depth ) * m;
			const double near0 = half + 0.1 * m, ring0 = half + 0.3 * m, ring1 = half + 1.0 * m;
			for ( int by = std::max( 0, static_cast<int>( ( col.cy - ring1 - y0 ) / bucket ) ); by <= std::min( bRows - 1, static_cast<int>( ( col.cy + ring1 - y0 ) / bucket ) ); ++by )
				for ( int bx = std::max( 0, static_cast<int>( ( col.cx - ring1 - x0 ) / bucket ) ); bx <= std::min( bCols - 1, static_cast<int>( ( col.cx + ring1 - x0 ) / bucket ) ); ++bx )
					for ( unsigned qi : buckets[static_cast<size_t>( by ) * bCols + bx] )
					{
						const ColumnPoint& q = points[qi];
						if ( q.h < lo || q.h >= hi + p.aboveReach * m ) continue;
						const double d = std::hypot( q.x - col.cx, q.y - col.cy );
						const int b = std::min( nBins - 1, static_cast<int>( ( q.h - lo ) / binH ) );
						if ( d <= near0 ) own[static_cast<size_t>( b )] += 1.0;
						else if ( d >= ring0 && d <= ring1 ) around[static_cast<size_t>( b )] += 1.0;
					}
			// round it in the band it stands alone (little there); a ceiling over it brings many times that
			const int bandBins = std::max( 1, std::min( nBins, static_cast<int>( ( hi - lo ) / binH ) ) );
			double aroundBand = 0.0, ownBand = 0.0;
			for ( int b = 0; b < bandBins; ++b ) { aroundBand += around[static_cast<size_t>( b )]; ownBand += own[static_cast<size_t>( b )]; }
			aroundBand /= bandBins;
			ownBand /= bandBins;
			const double spread = std::max( { 6.0, 4.0 * aroundBand, 0.5 * ownBand } );
			double top = -1.0;
			for ( int b = std::max( 0, bandBins - 5 ); b < nBins; ++b )
				if ( around[static_cast<size_t>( b )] >= spread ) { top = lo + b * binH; break; }
			if ( top < 0.0 )
			{
				int last = -1, gap = 0;
				for ( int b = 0; b < nBins; ++b )
				{
					if ( own[static_cast<size_t>( b )] > 0.0 ) { last = b; gap = 0; }
					else if ( last >= 0 && ++gap >= 5 ) break;
				}
				top = last >= 0 ? lo + ( last + 1 ) * binH : hi;
			}
			col.top = std::max( 2.0 * m, top ) / m;
		}
		// not a second time (two parts of one column split by a gap): two that overlap are one (the TSS corner had two
		// posts drawn one into the other)
		bool twice = false;
		for ( const Column& other : found )
			if ( std::hypot( other.cx - col.cx, other.cy - col.cy )
			     < 0.5 * ( std::max( other.width, other.depth ) + std::max( col.width, col.depth ) ) * m ) twice = true;
		if ( twice ) continue;
		found.push_back( col );
	}
	if ( stats ) stats->found += found.size();
	return found;
}
#undef COLUMN_REJECT

double UnseenInsides( const std::vector<unsigned char>& seen, const std::vector<float>& top, const std::vector<float>& low,
                      int cols, int rows, double cell, double unit, double minArea, double tallHeight, double* tallArea, size_t* regions )
{
	if ( tallArea ) *tallArea = 0.0;
	if ( regions ) *regions = 0;
	const size_t n = static_cast<size_t>( cols ) * rows;
	if ( cols < 3 || rows < 3 || seen.size() != n || top.size() != n || low.size() != n || cell <= 0.0 ) return 0.0;
	const double m = unit > 0.0 ? unit : 1.0;
	// the ground round each cell: the lowest point within 5 m (a min filter, along the rows then the columns)
	const float far = std::numeric_limits<float>::max();
	const int r = std::max( 1, static_cast<int>( std::lround( 5.0 * m / cell ) ) );
	std::vector<float> rowMin( n, far ), ground( n, far );
	for ( int y = 0; y < rows; ++y )
		for ( int x = 0; x < cols; ++x )
		{
			float v = far;
			for ( int k = std::max( 0, x - r ); k <= std::min( cols - 1, x + r ); ++k )
			{
				const size_t c = static_cast<size_t>( y ) * cols + k;
				if ( seen[c] && low[c] < v ) v = low[c];
			}
			rowMin[static_cast<size_t>( y ) * cols + x] = v;
		}
	for ( int y = 0; y < rows; ++y )
		for ( int x = 0; x < cols; ++x )
		{
			float v = far;
			for ( int k = std::max( 0, y - r ); k <= std::min( rows - 1, y + r ); ++k ) v = std::min( v, rowMin[static_cast<size_t>( k ) * cols + x] );
			ground[static_cast<size_t>( y ) * cols + x] = v;
		}
	std::vector<unsigned char> tall( n, 0 );
	size_t tallCells = 0;
	for ( size_t c = 0; c < n; ++c )
		if ( seen[c] && ground[c] < far && top[c] - ground[c] >= tallHeight * m ) { tall[c] = 1; ++tallCells; }
	if ( tallArea ) *tallArea = tallCells * cell * cell;
	// the unseen cores (unseen with nothing seen all round them): a gap of a cell or two in a wall does not join a
	// building's inside to the outside
	auto unseenAt = [&]( int x, int y ) { return x < 0 || y < 0 || x >= cols || y >= rows || !seen[static_cast<size_t>( y ) * cols + x]; };
	std::vector<unsigned char> core( n, 0 );
	for ( int y = 0; y < rows; ++y )
		for ( int x = 0; x < cols; ++x )
		{
			bool all = true;
			for ( int dy = -1; dy <= 1 && all; ++dy )
				for ( int dx = -1; dx <= 1 && all; ++dx ) all = unseenAt( x + dx, y + dy );
			core[static_cast<size_t>( y ) * cols + x] = all ? 1 : 0;
		}
	std::vector<int> label( n, 0 );
	std::vector<size_t> stack, part;
	std::vector<unsigned char> inRegion( n, 0 );
	double inside = 0.0;
	int next = 0;
	for ( size_t s = 0; s < n; ++s )
	{
		if ( !core[s] || label[s] ) continue;
		++next;
		label[s] = next;
		stack.assign( 1, s );
		part.clear();
		bool open = false;
		while ( !stack.empty() )
		{
			const size_t c = stack.back();
			stack.pop_back();
			part.push_back( c );
			const int x = static_cast<int>( c % cols ), y = static_cast<int>( c / cols );
			if ( x == 0 || y == 0 || x == cols - 1 || y == rows - 1 ) open = true; // the scan's outside
			const int nx[4] = { x - 1, x + 1, x, x }, ny[4] = { y, y, y - 1, y + 1 };
			for ( int k = 0; k < 4; ++k )
			{
				if ( nx[k] < 0 || ny[k] < 0 || nx[k] >= cols || ny[k] >= rows ) continue;
				const size_t j = static_cast<size_t>( ny[k] ) * cols + nx[k];
				if ( core[j] && !label[j] ) { label[j] = next; stack.push_back( j ); }
			}
		}
		if ( open ) continue;
		// grown back by a cell into the unseen cells round the core; its border = the scanned cells touching it
		std::vector<size_t> region;
		for ( size_t c : part )
		{
			const int x = static_cast<int>( c % cols ), y = static_cast<int>( c / cols );
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int xx = x + dx, yy = y + dy;
					if ( xx < 0 || yy < 0 || xx >= cols || yy >= rows ) continue;
					const size_t j = static_cast<size_t>( yy ) * cols + xx;
					if ( !seen[j] && !inRegion[j] ) { inRegion[j] = 1; region.push_back( j ); }
				}
		}
		const double area = region.size() * cell * cell;
		if ( area < minArea * m * m ) continue;
		size_t border = 0, standing = 0;
		std::vector<size_t> borderCells;
		for ( size_t c : region )
		{
			const int x = static_cast<int>( c % cols ), y = static_cast<int>( c / cols );
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int xx = x + dx, yy = y + dy;
					if ( xx < 0 || yy < 0 || xx >= cols || yy >= rows ) continue;
					const size_t j = static_cast<size_t>( yy ) * cols + xx;
					if ( seen[j] ) borderCells.push_back( j );
				}
		}
		std::sort( borderCells.begin(), borderCells.end() );
		borderCells.erase( std::unique( borderCells.begin(), borderCells.end() ), borderCells.end() );
		for ( size_t j : borderCells ) { ++border; standing += tall[j]; }
		if ( border == 0 || standing < 0.6 * border ) continue;
		inside += area;
		if ( regions ) ++*regions;
	}
	return inside;
}

size_t AddWallSteps( Ring& ringIn, const std::vector<Point>& points, double unit, double minStep, double minRun, double reach )
{
	const size_t n = ringIn.size();
	if ( n < 3 || points.size() < 100 || unit <= 0.0 || minRun <= 0.0 ) return 0;
	const double area0 = SignedArea( ringIn );
	if ( area0 == 0.0 ) return 0;
	// worked counter-clockwise: outwards is to the right of each edge
	const bool flipped = area0 < 0.0;
	Ring r = ringIn;
	if ( flipped ) std::reverse( r.begin(), r.end() );
	static const bool debug = std::getenv( "RT_STEPDBG" ) != nullptr;
	const double nan  = std::numeric_limits<double>::quiet_NaN();
	const double inf  = std::numeric_limits<double>::max();
	const double step = 0.5 * unit, fine = 0.025 * unit, lo = -reach * unit, hi = reach * unit;
	const double jump = minStep * unit, flat = 0.12 * unit; // a step at least; a run's faces within this of each other
	const int    fineBins = std::max( 1, static_cast<int>( std::lround( ( hi - lo ) / fine ) ) );
	const int    run      = std::max( 2, static_cast<int>( std::lround( minRun * unit / step ) ) ); // slices in the shortest run
	const double penalty  = 0.4 * run * jump * jump; // a new run costs this (squared distances): a step of 'jump' between two shortest runs pays for it

	struct Run
	{
		int    s0 = 0, s1 = 0; // its half-metre slices [s0, s1)
		double d  = 0.0;       // its distance from the edge, + = outwards (grid units)
		double u1 = 0.0;       // where it ends along the edge
	};
	std::vector<std::vector<Run>> runsOf( n );
	std::vector<std::pair<double, double>> near;
	std::vector<double> vals;
	for ( size_t i = 0; i < n; ++i )
	{
		const Point& A = r[i];
		const Point& B = r[( i + 1 ) % n];
		const double L = std::hypot( B.x - A.x, B.y - A.y );
		if ( L < 2.0 * minRun * unit ) continue;
		const int slices = static_cast<int>( std::ceil( L / step ) );
		if ( slices > 600 ) continue;
		const double ex = ( B.x - A.x ) / L, ey = ( B.y - A.y ) / L, nx = ey, ny = -ex;
		near.clear();
		const double bx0 = std::min( A.x, B.x ) - hi, bx1 = std::max( A.x, B.x ) + hi;
		const double by0 = std::min( A.y, B.y ) - hi, by1 = std::max( A.y, B.y ) + hi;
		for ( const Point& p : points )
		{
			if ( p.x < bx0 || p.x > bx1 || p.y < by0 || p.y > by1 ) continue;
			const double qx = p.x - A.x, qy = p.y - A.y;
			const double u = qx * ex + qy * ey, d = qx * nx + qy * ny;
			if ( u < 0.0 || u >= L || d <= lo || d >= hi ) continue;
			near.emplace_back( u, d );
		}
		if ( near.size() < 100 ) continue;
		// the wall's outer face every half metre: the outermost surface with at least a third as many points as the
		// densest one there (as SnapToWalls takes it), over the whole band
		std::vector<unsigned> hist( static_cast<size_t>( slices ) * fineBins, 0 ), inSlice( static_cast<size_t>( slices ), 0 );
		for ( const auto& ud : near )
		{
			const int sl = std::min( slices - 1, static_cast<int>( ud.first / step ) );
			const int b  = std::min( fineBins - 1, std::max( 0, static_cast<int>( ( ud.second - lo ) / fine ) ) );
			++hist[static_cast<size_t>( sl ) * fineBins + b];
			++inSlice[static_cast<size_t>( sl )];
		}
		std::vector<double> face( static_cast<size_t>( slices ), nan );
		int known = 0;
		for ( int sl = 0; sl < slices; ++sl )
		{
			if ( inSlice[static_cast<size_t>( sl )] < 20 ) continue;
			const unsigned* h = &hist[static_cast<size_t>( sl ) * fineBins];
			int j = static_cast<int>( std::max_element( h, h + fineBins ) - h );
			if ( h[j] < 8 ) continue;
			const unsigned floorCount = std::max( 8u, ( h[j] + 2 ) / 3 );
			for ( int k = fineBins - 1; k > j; --k )
			{
				if ( h[k] >= floorCount ) { j = k; break; }
			}
			face[static_cast<size_t>( sl )] = lo + ( j + 0.5 ) * fine;
			++known;
		}
		if ( known * 2 < slices ) continue; // the wall not seen along half of it
		// a single half metre off both its neighbours (which agree) is a ledge or a pipe, not a step
		for ( int sl = 1; sl + 1 < slices; ++sl )
		{
			const double a = face[static_cast<size_t>( sl - 1 )], b = face[static_cast<size_t>( sl )], c = face[static_cast<size_t>( sl + 1 )];
			if ( std::isnan( a ) || std::isnan( b ) || std::isnan( c ) ) continue;
			if ( std::fabs( a - c ) <= flat && std::fabs( b - a ) > jump && std::fabs( b - c ) > jump ) face[static_cast<size_t>( sl )] = nan;
		}
		// the fewest runs that fit the faces: squared distances from each run's mean, plus 'penalty' a run
		std::vector<double> cnt( static_cast<size_t>( slices ) + 1, 0.0 ), sum( cnt ), sum2( cnt );
		for ( int sl = 0; sl < slices; ++sl )
		{
			const double v = face[static_cast<size_t>( sl )];
			const bool   k = !std::isnan( v );
			cnt[static_cast<size_t>( sl ) + 1]  = cnt[static_cast<size_t>( sl )] + ( k ? 1.0 : 0.0 );
			sum[static_cast<size_t>( sl ) + 1]  = sum[static_cast<size_t>( sl )] + ( k ? v : 0.0 );
			sum2[static_cast<size_t>( sl ) + 1] = sum2[static_cast<size_t>( sl )] + ( k ? v * v : 0.0 );
		}
		auto cost = [&]( int a, int b ) -> double
		{
			const double c = cnt[static_cast<size_t>( b )] - cnt[static_cast<size_t>( a )];
			if ( c < std::max( 2.0, 0.5 * ( b - a ) ) ) return inf; // a run must have been seen along half of it
			const double s1 = sum[static_cast<size_t>( b )] - sum[static_cast<size_t>( a )];
			return std::max( 0.0, sum2[static_cast<size_t>( b )] - sum2[static_cast<size_t>( a )] - s1 * s1 / c );
		};
		std::vector<double> best( static_cast<size_t>( slices ) + 1, inf );
		std::vector<int>    from( static_cast<size_t>( slices ) + 1, -1 );
		best[0] = 0.0;
		for ( int e = run; e <= slices; ++e )
		{
			for ( int b = 0; b + run <= e; ++b )
			{
				if ( best[static_cast<size_t>( b )] == inf ) continue;
				const double c = cost( b, e );
				if ( c == inf ) continue;
				const double total = best[static_cast<size_t>( b )] + c + penalty;
				if ( total < best[static_cast<size_t>( e )] )
				{
					best[static_cast<size_t>( e )] = total;
					from[static_cast<size_t>( e )] = b;
				}
			}
		}
		if ( best[static_cast<size_t>( slices )] == inf ) continue;
		std::vector<Run> runs;
		for ( int e = slices; e > 0; e = from[static_cast<size_t>( e )] )
		{
			Run rn;
			rn.s0 = from[static_cast<size_t>( e )];
			rn.s1 = e;
			runs.push_back( rn );
		}
		std::reverse( runs.begin(), runs.end() );
		// each run's distance: the middle of its faces; runs closer than a step are one; every run flat
		auto settle = [&]( Run& rn ) -> double // the run's spread
		{
			vals.clear();
			for ( int sl = rn.s0; sl < rn.s1; ++sl )
			{
				if ( !std::isnan( face[static_cast<size_t>( sl )] ) ) vals.push_back( face[static_cast<size_t>( sl )] );
			}
			if ( vals.empty() ) return inf;
			std::nth_element( vals.begin(), vals.begin() + static_cast<long>( vals.size() / 2 ), vals.end() );
			rn.d = vals[vals.size() / 2];
			for ( double& v : vals ) v = std::fabs( v - rn.d );
			std::nth_element( vals.begin(), vals.begin() + static_cast<long>( vals.size() / 2 ), vals.end() );
			return 1.4826 * vals[vals.size() / 2];
		};
		bool ok = true;
		for ( Run& rn : runs ) ok = settle( rn ) <= flat && ok;
		for ( size_t k = 0; ok && k + 1 < runs.size(); )
		{
			if ( std::fabs( runs[k + 1].d - runs[k].d ) >= jump ) { ++k; continue; }
			runs[k].s1 = runs[k + 1].s1;
			runs.erase( runs.begin() + static_cast<long>( k ) + 1 );
			ok = settle( runs[k] ) <= flat;
		}
		if ( debug )
		{
			fprintf( stderr, "STEPS edge %zu: %.1f m, %d of %d half metres seen ->", i, L / unit, known, slices );
			for ( const Run& rn : runs ) fprintf( stderr, " [%.1f-%.1f m: %+.2f]", rn.s0 * 0.5, rn.s1 * 0.5, rn.d / unit );
			fprintf( stderr, "%s\n", ok ? "" : " (not flat: left)" );
		}
		if ( !ok || runs.size() < 2 ) continue;
		// where each step is: along the step's side where it was scanned, or else where one run's points give way to the next
		for ( size_t k = 0; k + 1 < runs.size(); ++k )
		{
			const double ua  = std::max( ( runs[k].s0 + 1 ) * step, ( runs[k].s1 - 2 ) * step );
			const double ub  = std::min( ( runs[k + 1].s1 - 1 ) * step, ( runs[k + 1].s0 + 2 ) * step );
			const double dLo = std::min( runs[k].d, runs[k + 1].d ) + 0.1 * unit, dHi = std::max( runs[k].d, runs[k + 1].d ) - 0.1 * unit;
			vals.clear();
			for ( const auto& ud : near )
			{
				if ( ud.first > ua && ud.first < ub && ud.second > dLo && ud.second < dHi ) vals.push_back( ud.first );
			}
			double at = runs[k].s1 * step;
			if ( vals.size() >= 10 )
			{
				std::nth_element( vals.begin(), vals.begin() + static_cast<long>( vals.size() / 2 ), vals.end() );
				at = vals[vals.size() / 2];
			}
			else
			{
				// the place (every 10 cm) with the fewest points on the wrong side of it
				const double band = 0.1 * unit;
				double bestWrong = inf;
				for ( double u = ua; u <= ub; u += 0.1 * unit )
				{
					double wrong = 0.0;
					for ( const auto& ud : near )
					{
						if ( ud.first <= ua || ud.first >= ub ) continue;
						if ( ud.first > u && std::fabs( ud.second - runs[k].d ) < band ) wrong += 1.0;
						if ( ud.first < u && std::fabs( ud.second - runs[k + 1].d ) < band ) wrong += 1.0;
					}
					if ( wrong < bestWrong ) { bestWrong = wrong; at = u; }
				}
			}
			runs[k].u1 = std::max( ua, std::min( ub, at ) );
		}
		runs.back().u1 = L;
		runsOf[i] = runs;
	}
	auto unitDir = [&]( size_t i, double& ex, double& ey )
	{
		const Point& A = r[i];
		const Point& B = r[( i + 1 ) % n];
		const double L = std::hypot( B.x - A.x, B.y - A.y );
		ex = L > 0.0 ? ( B.x - A.x ) / L : 1.0;
		ey = L > 0.0 ? ( B.y - A.y ) / L : 0.0;
	};
	// a corner moves along its other edge: a run off the edge at its end needs a neighbour that turns away from it
	for ( size_t i = 0; i < n; ++i )
	{
		std::vector<Run>& runs = runsOf[i];
		if ( runs.size() < 2 ) { runs.clear(); continue; }
		double ex, ey, px, py, qx, qy;
		unitDir( i, ex, ey );
		unitDir( ( i + n - 1 ) % n, px, py );
		unitDir( ( i + 1 ) % n, qx, qy );
		const bool startTurns = std::fabs( px * ey - py * ex ) >= 0.5, endTurns = std::fabs( ex * qy - ey * qx ) >= 0.5;
		if ( ( !startTurns && std::fabs( runs.front().d ) >= 0.5 * jump ) || ( !endTurns && std::fabs( runs.back().d ) >= 0.5 * jump ) )
		{
			runs.clear();
			continue;
		}
		if ( !startTurns ) runs.front().d = 0.0;
		if ( !endTurns ) runs.back().d = 0.0;
	}
	auto build = [&]( const std::vector<unsigned char>& use ) -> Ring
	{
		Ring out;
		for ( size_t i = 0; i < n; ++i )
		{
			const size_t p  = ( i + n - 1 ) % n;
			const double dp = use[p] ? runsOf[p].back().d : 0.0;
			const double di = use[i] ? runsOf[i].front().d : 0.0;
			double ex, ey, px, py;
			unitDir( i, ex, ey );
			unitDir( p, px, py );
			Point C = r[i];
			if ( dp != 0.0 || di != 0.0 )
			{
				// the previous edge's line moved out by dp meets this edge's moved out by di (outwards = (dy, -dx))
				const double ax = r[i].x + dp * py, ay = r[i].y - dp * px;
				const double bx = r[i].x + di * ey, by = r[i].y - di * ex;
				const double cross = px * ey - py * ex;
				if ( std::fabs( cross ) > 1e-9 )
				{
					const double t = ( ( bx - ax ) * ey - ( by - ay ) * ex ) / cross;
					C = { ax + t * px, ay + t * py };
				}
			}
			out.push_back( C );
			if ( !use[i] ) continue;
			const std::vector<Run>& runs = runsOf[i];
			for ( size_t k = 0; k + 1 < runs.size(); ++k )
			{
				const double u = runs[k].u1;
				out.push_back( { r[i].x + u * ex + runs[k].d * ey, r[i].y + u * ey - runs[k].d * ex } );
				out.push_back( { r[i].x + u * ex + runs[k + 1].d * ey, r[i].y + u * ey - runs[k + 1].d * ex } );
			}
		}
		return out;
	};
	std::vector<unsigned char> use( n, 0 );
	size_t steps = 0;
	for ( size_t i = 0; i < n; ++i )
	{
		if ( runsOf[i].size() < 2 ) continue;
		use[i] = 1;
		const Ring   trial = build( use );
		const double area  = SignedArea( trial );
		if ( trial.size() < 3 || area <= 0.0 || std::fabs( area - area0 * ( flipped ? -1.0 : 1.0 ) ) > 0.25 * std::fabs( area0 ) || selfIntersects( trial ) )
		{
			use[i] = 0;
			continue;
		}
		steps += runsOf[i].size() - 1;
	}
	if ( steps == 0 ) return 0;
	Ring out = build( use );
	if ( flipped ) std::reverse( out.begin(), out.end() );
	ringIn.swap( out );
	return steps;
}

//! The chamfers of 'ring' (a short edge about 45 degrees to its two neighbours, which are square to each other):
//! 'decide' (b, P, c, outer corner) says whether the corner P the chamfer b -> c cut off is to be put back; the two
//! sides then run on to meet at P. Returns how many were put back.
static size_t restoreChamfers( Ring& ring, double maxLength, const std::function<bool( const Point&, const Point&, const Point&, bool )>& decide )
{
	if ( ring.size() < 5 )
	{
		return 0;
	}
	const double orient   = SignedArea( ring ) >= 0.0 ? 1.0 : -1.0; // counter-clockwise: an outer corner turns left
	const double square   = std::sin( 10.0 * PI / 180.0 );          // the two sides: within 10 degrees of square
	const double diagonal = std::cos( PI / 4.0 );                    // the chamfer: about 45 degrees to each
	size_t restored = 0;
	bool   changed  = true;
	while ( changed && ring.size() >= 5 )
	{
		changed = false;
		const size_t n = ring.size();
		for ( size_t i = 0; i < n && !changed; ++i )
		{
			// a -> b, the chamfer b -> c, c -> d
			const size_t ib = ( i + 1 ) % n, ic = ( i + 2 ) % n;
			const Point a = ring[i], b = ring[ib], c = ring[ic], d = ring[( i + 3 ) % n];
			const double l1 = std::hypot( b.x - a.x, b.y - a.y );
			const double lc = std::hypot( c.x - b.x, c.y - b.y );
			const double l2 = std::hypot( d.x - c.x, d.y - c.y );
			if ( lc <= 0.0 || lc > maxLength || l1 < 0.7 * lc || l2 < 0.7 * lc ) continue;
			const double u1x = ( b.x - a.x ) / l1, u1y = ( b.y - a.y ) / l1;
			const double ucx = ( c.x - b.x ) / lc, ucy = ( c.y - b.y ) / lc;
			const double u2x = ( d.x - c.x ) / l2, u2y = ( d.y - c.y ) / l2;
			const double turn = u1x * u2y - u1y * u2x;
			if ( std::fabs( u1x * u2x + u1y * u2y ) > square ) continue;
			if ( std::fabs( u1x * ucx + u1y * ucy - diagonal ) > 0.2 || std::fabs( ucx * u2x + ucy * u2y - diagonal ) > 0.2 ) continue;
			// both turns the same way as the corner (a cut-off corner, not a step)
			if ( ( u1x * ucy - u1y * ucx ) * turn <= 0.0 || ( ucx * u2y - ucy * u2x ) * turn <= 0.0 ) continue;
			// where the two sides meet: b + s u1 = c - t u2
			const double ex = c.x - b.x, ey = c.y - b.y;
			const double sAlong = ( ex * u2y - ey * u2x ) / turn;
			const double tAlong = ( u1x * ey - u1y * ex ) / turn;
			if ( sAlong <= 0.0 || tAlong <= 0.0 || sAlong > maxLength || tAlong > maxLength ) continue;
			const Point P{ b.x + sAlong * u1x, b.y + sAlong * u1y };
			if ( !decide( b, P, c, turn * orient > 0.0 ) ) continue;
			Ring trial = ring;
			trial[ib] = P;
			trial.erase( trial.begin() + static_cast<std::ptrdiff_t>( ic ) );
			if ( trial.size() < 3 || selfIntersects( trial ) ) continue;
			ring.swap( trial );
			++restored;
			changed = true;
		}
	}
	return restored;
}

size_t RestoreCorners( Ring& ring, const std::vector<int>& labels, int cols, int rows, int label, double originX, double originY,
                       double cell, double maxLength, double minCover )
{
	if ( cell <= 0.0 || cols <= 0 || rows <= 0 || labels.size() < static_cast<size_t>( cols ) * rows )
	{
		return 0;
	}
	static const bool debug = std::getenv( "RT_CORNERDBG" ) != nullptr;
	return restoreChamfers( ring, maxLength, [&]( const Point& b, const Point& P, const Point& c, bool outerCorner )
	{
		// the cells whose centres are in the triangle the chamfer cut off
		const int x0 = std::max( 0, static_cast<int>( std::floor( ( std::min( { b.x, c.x, P.x } ) - originX ) / cell ) ) );
		const int x1 = std::min( cols - 1, static_cast<int>( std::floor( ( std::max( { b.x, c.x, P.x } ) - originX ) / cell ) ) );
		const int y0 = std::max( 0, static_cast<int>( std::floor( ( std::min( { b.y, c.y, P.y } ) - originY ) / cell ) ) );
		const int y1 = std::min( rows - 1, static_cast<int>( std::floor( ( std::max( { b.y, c.y, P.y } ) - originY ) / cell ) ) );
		auto side = []( const Point& p, const Point& q, double x, double y ) { return ( q.x - p.x ) * ( y - p.y ) - ( q.y - p.y ) * ( x - p.x ); };
		size_t total = 0, covered = 0;
		for ( int y = y0; y <= y1; ++y )
		{
			for ( int x = x0; x <= x1; ++x )
			{
				const double cx = originX + ( x + 0.5 ) * cell, cy = originY + ( y + 0.5 ) * cell;
				const double s1 = side( b, P, cx, cy ), s2 = side( P, c, cx, cy ), s3 = side( c, b, cx, cy );
				if ( ( s1 < 0.0 || s2 < 0.0 || s3 < 0.0 ) && ( s1 > 0.0 || s2 > 0.0 || s3 > 0.0 ) ) continue;
				++total;
				const int v = labels[static_cast<size_t>( y ) * cols + x];
				// an outer corner grows over this building's own cells; an inner one gives up only cells no building has
				if ( outerCorner ? v == label : v != 0 ) ++covered;
			}
		}
		const double share = total ? static_cast<double>( covered ) / total : ( outerCorner ? 1.0 : 0.0 ); // smaller than a cell: square it
		const bool restore = outerCorner ? share >= minCover : share <= 1.0 - minCover;
		if ( debug )
		{
			fprintf( stderr, "CORNER label %d %s chamfer %.2f at (%.1f %.1f): %zu of %zu cells -> %s\n", label, outerCorner ? "outer" : "inner",
			         std::hypot( c.x - b.x, c.y - b.y ), P.x, P.y, covered, total, restore ? "restored" : "kept" );
		}
		return restore;
	} );
}

size_t RestoreCorners( Ring& ring, const std::vector<Point>& points, double unit, double maxLength )
{
	if ( points.empty() || unit <= 0.0 )
	{
		return 0;
	}
	static const bool debug = std::getenv( "RT_CORNERDBG" ) != nullptr;
	const double band = 0.3 * unit;
	return restoreChamfers( ring, maxLength, [&]( const Point& b, const Point& P, const Point& c, bool outerCorner )
	{
		// the wall's points along the two sides towards the corner (their far 60 %, where the chamfer is well away) and
		// along the middle 60 % of the chamfer, per metre
		struct Piece
		{
			Point  from, to;
			double t0, t1;
			double length = 0.0, count = 0.0;
		};
		Piece pieces[3] = { { b, P, 0.4, 1.0 }, { P, c, 0.0, 0.6 }, { b, c, 0.2, 0.8 } };
		double bx0 = std::min( { b.x, c.x, P.x } ) - band, bx1 = std::max( { b.x, c.x, P.x } ) + band;
		double by0 = std::min( { b.y, c.y, P.y } ) - band, by1 = std::max( { b.y, c.y, P.y } ) + band;
		for ( Piece& pc : pieces ) pc.length = std::hypot( pc.to.x - pc.from.x, pc.to.y - pc.from.y );
		for ( const Point& p : points )
		{
			if ( p.x < bx0 || p.x > bx1 || p.y < by0 || p.y > by1 ) continue;
			for ( Piece& pc : pieces )
			{
				if ( pc.length <= 0.0 ) continue;
				const double ux = ( pc.to.x - pc.from.x ) / pc.length, uy = ( pc.to.y - pc.from.y ) / pc.length;
				const double t = ( ( p.x - pc.from.x ) * ux + ( p.y - pc.from.y ) * uy ) / pc.length;
				if ( t < pc.t0 || t > pc.t1 ) continue;
				if ( std::fabs( ( p.x - pc.from.x ) * uy - ( p.y - pc.from.y ) * ux ) <= band ) pc.count += 1.0;
			}
		}
		const double sides   = pieces[0].count + pieces[1].count;
		const double sideLen = 0.6 * ( pieces[0].length + pieces[1].length ) / unit;
		const double cutLen  = 0.6 * pieces[2].length / unit;
		const double sideDensity = sideLen > 0.0 ? sides / sideLen : 0.0;
		const double cutDensity  = cutLen > 0.0 ? pieces[2].count / cutLen : 0.0;
		// the walls run on into the corner, and not along the cut: square it. Nothing seen of either: left as it is
		const bool restore = sides >= 20.0 && sideDensity >= 2.0 * cutDensity;
		if ( debug )
		{
			fprintf( stderr, "CORNER %s chamfer %.2f m at (%.1f %.1f): %.0f points along the sides (%.0f a metre), %.0f along the cut (%.0f a metre) -> %s\n",
			         outerCorner ? "outer" : "inner", std::hypot( c.x - b.x, c.y - b.y ) / unit, P.x, P.y, sides, sideDensity, pieces[2].count,
			         cutDensity, restore ? "restored" : "kept" );
		}
		return restore;
	} );
}

double LostWalls( const Ring& runs, const Ring& outline, double metre, double near, double shortest )
{
	return lostWalls( runs, outline, metre, near, std::numeric_limits<double>::quiet_NaN(), shortest );
}

Ring EdgeOnPoints( const Ring& edge, const std::vector<Point>& points, double unit, double inside, double outside, double spacing )
{
	if ( edge.size() < 3 || points.size() < 20 || unit <= 0.0 ) return Ring();
	Ring ring = edge;
	if ( SignedArea( ring ) < 0.0 ) std::reverse( ring.begin(), ring.end() );
	// the edge every half metre
	const double stepLen = 0.5 * unit;
	Ring s;
	double carry = 0.0;
	for ( size_t i = 0; i < ring.size(); ++i )
	{
		const Point& A = ring[i];
		const Point& B = ring[( i + 1 ) % ring.size()];
		const double L = std::hypot( B.x - A.x, B.y - A.y );
		double t = carry;
		while ( t < L )
		{
			s.push_back( { A.x + ( B.x - A.x ) * t / L, A.y + ( B.y - A.y ) * t / L } );
			t += stepLen;
		}
		carry = t - L;
	}
	const size_t n = s.size();
	if ( n < 12 ) return Ring();
	// the points in buckets as wide as the search round each half metre reaches
	const double along  = 0.3 * unit;
	const double bucket = std::max( std::hypot( std::max( inside, outside ), along ), 0.1 * unit );
	double x0 = std::numeric_limits<double>::max(), y0 = x0, x1 = -x0, y1 = -x0;
	for ( const Point& p : points ) { x0 = std::min( x0, p.x ); y0 = std::min( y0, p.y ); x1 = std::max( x1, p.x ); y1 = std::max( y1, p.y ); }
	const long cols = static_cast<long>( ( x1 - x0 ) / bucket ) + 1, rows = static_cast<long>( ( y1 - y0 ) / bucket ) + 1;
	if ( cols <= 0 || rows <= 0 || static_cast<double>( cols ) * rows > 4.0e7 ) return Ring();
	std::vector<size_t> start( static_cast<size_t>( cols * rows ) + 1, 0 ), items( points.size() );
	auto bucketOf = [&]( const Point& p ) { return static_cast<size_t>( static_cast<long>( ( p.y - y0 ) / bucket ) * cols + static_cast<long>( ( p.x - x0 ) / bucket ) ); };
	for ( const Point& p : points ) ++start[bucketOf( p ) + 1];
	for ( size_t c = 1; c < start.size(); ++c ) start[c] += start[c - 1];
	{
		std::vector<size_t> fill( start.begin(), start.end() - 1 );
		for ( size_t i = 0; i < points.size(); ++i ) items[fill[bucketOf( points[i] )]++] = i;
	}
	std::vector<double> moveBy( n, 0.0 ); // along the outward side
	std::vector<Point>  side( n, Point{ 0.0, 0.0 } );
	size_t found = 0;
	for ( size_t i = 0; i < n; ++i )
	{
		// its outward side (the right of a counter-clockwise ring), from the edge a metre either way
		const Point& P = s[( i + n - 2 ) % n];
		const Point& Q = s[( i + 2 ) % n];
		const double L = std::hypot( Q.x - P.x, Q.y - P.y );
		if ( L <= 0.0 ) continue;
		const double ux = ( Q.x - P.x ) / L, uy = ( Q.y - P.y ) / L, nx = uy, ny = -ux;
		side[i] = { nx, ny };
		const long cx = static_cast<long>( std::floor( ( s[i].x - x0 ) / bucket ) ), cy = static_cast<long>( std::floor( ( s[i].y - y0 ) / bucket ) );
		double best = -std::numeric_limits<double>::max();
		for ( long y = std::max( 0L, cy - 1 ); y <= std::min( rows - 1, cy + 1 ); ++y )
			for ( long x = std::max( 0L, cx - 1 ); x <= std::min( cols - 1, cx + 1 ); ++x )
			{
				const size_t c = static_cast<size_t>( y * cols + x );
				for ( size_t k = start[c]; k < start[c + 1]; ++k )
				{
					const double qx = points[items[k]].x - s[i].x, qy = points[items[k]].y - s[i].y;
					const double a = qx * ux + qy * uy, t = qx * nx + qy * ny;
					if ( std::fabs( a ) <= along && t >= -inside && t <= outside && t > best ) best = t;
				}
			}
		if ( best == -std::numeric_limits<double>::max() ) continue;
		moveBy[i] = best + 0.5 * spacing;
		++found;
	}
	if ( 2 * found < n ) return Ring();
	auto moved = [&]( const std::vector<double>& by )
	{
		Ring out( n );
		for ( size_t i = 0; i < n; ++i ) out[i] = { s[i].x + side[i].x * by[i], s[i].y + side[i].y * by[i] };
		return out;
	};
	Ring out = moved( moveBy );
	if ( SignedArea( out ) > 0.0 && !selfIntersects( out ) ) return out;
	// two half metres crossing over (at a notch, one moved past its neighbour): each move the middle one of five
	std::vector<double> median( n );
	for ( size_t i = 0; i < n; ++i )
	{
		double w[5];
		for ( int k = -2; k <= 2; ++k ) w[k + 2] = moveBy[( i + n + k ) % n];
		std::nth_element( w, w + 2, w + 5 );
		median[i] = w[2];
	}
	out = moved( median );
	if ( SignedArea( out ) <= 0.0 || selfIntersects( out ) ) return Ring();
	return out;
}

void RingOverLabels( const Ring& ring, const std::vector<int>& labels, int cols, int rows, int label, double originX, double originY, double cs,
                     double& ownOutside, double& othersInside )
{
	ownOutside = othersInside = 0.0;
	if ( ring.size() < 3 || cols <= 0 || rows <= 0 ) return;
	size_t own = 0, lost = 0, taken = 0;
	std::vector<double> crossings;
	for ( int y = 0; y < rows; ++y )
	{
		const double wy = originY + ( y + 0.5 ) * cs;
		crossings.clear();
		for ( size_t i = 0; i < ring.size(); ++i )
		{
			const Point& a = ring[i];
			const Point& b = ring[( i + 1 ) % ring.size()];
			if ( ( a.y <= wy ) != ( b.y <= wy ) ) crossings.push_back( a.x + ( wy - a.y ) * ( b.x - a.x ) / ( b.y - a.y ) );
		}
		std::sort( crossings.begin(), crossings.end() );
		size_t k = 0;
		for ( int x = 0; x < cols; ++x )
		{
			const double wx = originX + ( x + 0.5 ) * cs;
			while ( k < crossings.size() && crossings[k] < wx ) ++k;
			const bool inside = ( k % 2 ) == 1;
			const int  l      = labels[static_cast<size_t>( y ) * cols + x];
			if ( l == label )
			{
				++own;
				if ( !inside ) ++lost;
			}
			else if ( l > 0 && inside )
			{
				++taken;
			}
		}
	}
	if ( own )
	{
		ownOutside   = double( lost ) / double( own );
		othersInside = double( taken ) / double( own );
	}
}

} // namespace BuildingOutlines
