// Leica Cloud Mapper AI plugin
// Twenty chat styles - see ccChatStyles.h. The text chat is a QTextBrowser: what it draws is HTML of the kind QTextDocument
// reads (tables with cell colours, fonts, colours, no rounded corners), so every style is built from those

#include "ccChatStyles.h"

#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRegularExpression>
#include <QSettings>
#include <QTextDocument>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace ChatStyles
{
namespace
{
	struct Style
	{
		const char* key;
		const char* name;
		const char* note;
	};
	const Style kStyles[] = {
		{ "steps", "Steps", "each job a card with its result, files and Undo; the day's PDF report" },
		{ "classic", "Classic", "the conversation as text: the name, then the message" },
		{ "bubbles", "Bubbles", "your messages on the right in colour, the AI's on the left" },
		{ "telegram", "Telegram", "chat bubbles with the time and ticks under each" },
		{ "teams", "Teams / Slack", "a round badge, the name and the time on each message" },
		{ "cards", "Cards", "each message a card with a coloured edge" },
		{ "timeline", "Timeline", "the time down the side, each message a dot on the line" },
		{ "terminal", "Terminal", "green prompts on black, like a command window" },
		{ "notebook", "Notebook", "In [1] / Out [1] blocks, like Jupyter" },
		{ "memo", "Email / memo", "each answer a short memo: from, to, time" },
		{ "report", "Report", "a running document: numbered requests, the answers under them" },
		{ "compact", "Compact", "one line a message, small - more fits on screen" },
		{ "large", "Large text", "big letters, wide spacing - easy to read" },
		{ "minimal", "Minimal", "no names or boxes, just the text and a thin line" },
		{ "kanban", "Kanban", "asked, running and done in three columns" },
		{ "checklist", "Checklist", "each request ticked off, the answer under it" },
		{ "logbook", "Field logbook", "date, time, who and entry in a ruled log" },
		{ "qa", "Q & A", "the question big, the answer under it" },
		{ "threads", "Threads", "the answers indented under the request they follow" },
		{ "dashboard", "Dashboard", "the newest answer big at the top, the history small under it" },
		{ "agent", "Agent", "a support chat: the agent's round icon, online, bubbles and times" },
	};

	QString esc( const QString& text )
	{
		QString s = text.trimmed().toHtmlEscaped();
		s.replace( '\n', QStringLiteral( "<br>" ) );
		return s;
	}

	//! the message's words as HTML (markdown made into HTML: its body only)
	QString body( const Message& m )
	{
		if ( !m.markdown ) return esc( m.text );
		QTextDocument doc;
		doc.setMarkdown( m.text.trimmed() );
		const QString html = doc.toHtml();
		const int open = html.indexOf( QStringLiteral( "<body" ) );
		const int from = open < 0 ? -1 : html.indexOf( '>', open );
		const int to   = html.lastIndexOf( QStringLiteral( "</body>" ) );
		return ( from >= 0 && to > from ) ? html.mid( from + 1, to - from - 1 ) : esc( m.text );
	}

	//! one line of words (the compact and dashboard styles)
	QString oneLine( const Message& m )
	{
		QString s = m.text.trimmed();
		s.replace( QRegularExpression( QStringLiteral( "\\s*\\n+\\s*" ) ), QStringLiteral( "  ·  " ) );
		s.remove( QRegularExpression( QStringLiteral( "[*_`#]" ) ) );
		return s.toHtmlEscaped();
	}

	QString pictures( const Message& m, int base )
	{
		QString out;
		for ( int i = 0; i < m.pictures.size(); ++i )
		{
			const QImage& image = m.pictures[i].second;
			const QString img = QStringLiteral( "<img src=\"lcm-chat://%1\" width=\"%2\" height=\"%3\" title=\"%4\">" )
			                        .arg( base + i ).arg( image.width() ).arg( image.height() ).arg( m.pictures[i].first.toHtmlEscaped() );
			out += m.link.isEmpty() ? img : QStringLiteral( "<a href=\"%1\">%2</a>" ).arg( QUrl::fromLocalFile( m.link ).toString(), img );
			out += QStringLiteral( "&nbsp;&nbsp;" );
		}
		return out.isEmpty() ? out : QStringLiteral( "<p style=\"margin-top:6px\">%1</p>" ).arg( out );
	}

	enum Role { User, Ai, Other, Pictures };
	Role roleOf( const Message& m )
	{
		if ( m.who.isEmpty() ) return Pictures;
		if ( m.who == QLatin1String( "You" ) ) return User;
		if ( m.who == QLatin1String( "Assistant" ) ) return Ai;
		return Other;
	}

	QString shown( const Message& m )
	{
		return m.who == QLatin1String( "Assistant" ) ? QStringLiteral( "AI Assistant" ) : m.who;
	}
}

int Count()
{
	return static_cast<int>( std::size( kStyles ) );
}

int AgentIconCount()
{
	return 10;
}

QString AgentIconName( int design )
{
	static const char* names[] = { "Headset agent", "Robot", "Smiley", "AI letters", "Speech bubble",
	                               "Sparkles", "Owl", "Surveyor's hard hat", "Scan dots", "LC monogram" };
	return QString::fromLatin1( names[std::max( 1, std::min( 10, design ) ) - 1] );
}

int AgentIcon()
{
	return std::max( 1, std::min( 10, QSettings().value( "qAniqAI/agentIcon", 1 ).toInt() ) );
}

void SetAgentIcon( int design )
{
	QSettings().setValue( "qAniqAI/agentIcon", std::max( 1, std::min( 10, design ) ) );
}

QString AvatarUrl( const QString& who )
{
	const QString w = who == QLatin1String( "Assistant" ) ? QStringLiteral( "ai" )
	                : who == QLatin1String( "You" ) ? QStringLiteral( "you" )
	                : who == QLatin1String( "Action" ) ? QStringLiteral( "action" )
	                : who == QLatin1String( "Note" ) ? QStringLiteral( "note" ) : QStringLiteral( "error" );
	return QStringLiteral( "lcm-avatar://" ) + w;
}

QImage Avatar( int design, const QString& who, const AiTheme::Theme& t, int size )
{
	QImage image( size, size, QImage::Format_ARGB32_Premultiplied );
	image.fill( Qt::transparent );
	QPainter p( &image );
	p.setRenderHint( QPainter::Antialiasing, true );
	p.scale( size / 64.0, size / 64.0 ); // (drawn on 64 x 64)
	const QColor accent( t.accent ), white( 255, 255, 255 ), dark( 40, 40, 46 );
	auto disc = [&]( const QColor& c )
	{
		p.setPen( Qt::NoPen );
		p.setBrush( c );
		p.drawEllipse( QRectF( 1, 1, 62, 62 ) );
	};
	auto letters = [&]( const QString& s, const QColor& c, int px )
	{
		QFont f( "Segoe UI" );
		f.setPixelSize( px );
		f.setBold( true );
		p.setFont( f );
		p.setPen( c );
		p.drawText( QRectF( 0, 0, 64, 64 ), Qt::AlignCenter, s );
	};
	// the others: you, Leica's actions, errors, notes
	if ( who == QLatin1String( "You" ) )
	{
		disc( QColor( 138, 143, 152 ) );
		p.setBrush( white );
		p.drawEllipse( QRectF( 22, 13, 20, 20 ) );
		p.drawChord( QRectF( 12, 36, 40, 34 ), 0, 180 * 16 );
		return image;
	}
	if ( who == QLatin1String( "Action" ) )
	{
		disc( QColor( 23, 150, 130 ) );
		p.setPen( QPen( white, 5, Qt::SolidLine, Qt::FlatCap ) );
		for ( int k = 0; k < 8; ++k )
		{
			const double a = k * 3.14159265 / 4;
			p.drawLine( QPointF( 32 + 13 * std::cos( a ), 32 + 13 * std::sin( a ) ), QPointF( 32 + 19 * std::cos( a ), 32 + 19 * std::sin( a ) ) );
		}
		p.setPen( QPen( white, 5 ) );
		p.setBrush( Qt::NoBrush );
		p.drawEllipse( QPointF( 32, 32 ), 10, 10 );
		return image;
	}
	if ( who == QLatin1String( "Note" ) )
	{
		disc( QColor( 59, 130, 246 ) );
		letters( QStringLiteral( "i" ), white, 36 );
		return image;
	}
	if ( who != QLatin1String( "Assistant" ) )
	{
		disc( QColor( 229, 72, 77 ) );
		letters( QStringLiteral( "!" ), white, 38 );
		return image;
	}
	// the agent
	switch ( std::max( 1, std::min( 10, design ) ) )
	{
		case 1: // a headset agent: a face, the headband over it, the ear cups and the microphone
		{
			disc( accent );
			p.setBrush( white );
			p.drawEllipse( QRectF( 18, 16, 28, 30 ) );
			p.setBrush( Qt::NoBrush );
			p.setPen( QPen( dark, 4.5, Qt::SolidLine, Qt::RoundCap ) );
			p.drawArc( QRectF( 13, 10, 38, 38 ), 20 * 16, 140 * 16 );
			p.setPen( Qt::NoPen );
			p.setBrush( dark );
			p.drawRoundedRect( QRectF( 11, 27, 8, 13 ), 3, 3 );
			p.drawRoundedRect( QRectF( 45, 27, 8, 13 ), 3, 3 );
			p.setPen( QPen( dark, 3, Qt::SolidLine, Qt::RoundCap ) );
			p.setBrush( Qt::NoBrush );
			p.drawArc( QRectF( 17, 22, 32, 30 ), 270 * 16, 80 * 16 );
			p.setPen( Qt::NoPen );
			p.setBrush( dark );
			p.drawEllipse( QRectF( 30, 47, 6, 5 ) );
			p.drawEllipse( QRectF( 25, 27, 4, 5 ) );
			p.drawEllipse( QRectF( 35, 27, 4, 5 ) );
			p.setPen( QPen( dark, 2, Qt::SolidLine, Qt::RoundCap ) );
			p.drawArc( QRectF( 26, 30, 12, 8 ), 200 * 16, 140 * 16 );
			p.setPen( Qt::NoPen );
			p.setBrush( white );
			p.drawChord( QRectF( 14, 50, 36, 26 ), 0, 180 * 16 );
			break;
		}
		case 2: // a robot: a square head, round eyes, an aerial
		{
			disc( accent );
			p.setPen( QPen( white, 3, Qt::SolidLine, Qt::RoundCap ) );
			p.drawLine( QPointF( 32, 18 ), QPointF( 32, 11 ) );
			p.setPen( Qt::NoPen );
			p.setBrush( white );
			p.drawEllipse( QPointF( 32, 10 ), 3.5, 3.5 );
			p.drawRoundedRect( QRectF( 14, 18, 36, 30 ), 8, 8 );
			p.drawRoundedRect( QRectF( 9, 27, 6, 12 ), 2, 2 );
			p.drawRoundedRect( QRectF( 49, 27, 6, 12 ), 2, 2 );
			p.setBrush( accent );
			p.drawEllipse( QPointF( 25, 31 ), 4.5, 4.5 );
			p.drawEllipse( QPointF( 39, 31 ), 4.5, 4.5 );
			p.drawRoundedRect( QRectF( 25, 39, 14, 3.5 ), 1.5, 1.5 );
			break;
		}
		case 3: // a smiley
		{
			disc( QColor( 255, 196, 0 ) );
			p.setBrush( dark );
			p.drawEllipse( QPointF( 24, 26 ), 4, 5 );
			p.drawEllipse( QPointF( 40, 26 ), 4, 5 );
			p.setBrush( Qt::NoBrush );
			p.setPen( QPen( dark, 4, Qt::SolidLine, Qt::RoundCap ) );
			p.drawArc( QRectF( 18, 24, 28, 22 ), 200 * 16, 140 * 16 );
			break;
		}
		case 4: // the letters AI
			disc( accent );
			letters( QStringLiteral( "AI" ), white, 26 );
			break;
		case 5: // a speech bubble with three dots
		{
			disc( accent );
			p.setBrush( white );
			p.drawRoundedRect( QRectF( 12, 16, 40, 26 ), 9, 9 );
			p.drawPolygon( QPolygonF( { QPointF( 20, 40 ), QPointF( 18, 50 ), QPointF( 30, 41 ) } ) );
			p.setBrush( accent );
			for ( int k = 0; k < 3; ++k ) p.drawEllipse( QPointF( 22 + k * 10, 29 ), 3.2, 3.2 );
			break;
		}
		case 6: // sparkles
		{
			disc( accent );
			auto star = [&]( double cx, double cy, double r )
			{
				QPainterPath path;
				path.moveTo( cx, cy - r );
				path.quadTo( cx, cy, cx + r, cy );
				path.quadTo( cx, cy, cx, cy + r );
				path.quadTo( cx, cy, cx - r, cy );
				path.quadTo( cx, cy, cx, cy - r );
				p.setBrush( white );
				p.drawPath( path );
			};
			star( 28, 34, 17 );
			star( 46, 18, 8 );
			break;
		}
		case 7: // an owl: big eyes, a small beak
		{
			disc( QColor( 120, 86, 60 ) );
			p.setBrush( white );
			p.drawEllipse( QPointF( 23, 29 ), 10, 10 );
			p.drawEllipse( QPointF( 41, 29 ), 10, 10 );
			p.setBrush( dark );
			p.drawEllipse( QPointF( 24, 30 ), 4.5, 4.5 );
			p.drawEllipse( QPointF( 40, 30 ), 4.5, 4.5 );
			p.setBrush( QColor( 255, 170, 30 ) );
			p.drawPolygon( QPolygonF( { QPointF( 28, 39 ), QPointF( 36, 39 ), QPointF( 32, 47 ) } ) );
			p.setBrush( QColor( 120, 86, 60 ).darker( 130 ) );
			p.drawPolygon( QPolygonF( { QPointF( 12, 18 ), QPointF( 20, 12 ), QPointF( 22, 20 ) } ) );
			p.drawPolygon( QPolygonF( { QPointF( 52, 18 ), QPointF( 44, 12 ), QPointF( 42, 20 ) } ) );
			break;
		}
		case 8: // a surveyor in a hard hat
		{
			disc( accent );
			p.setBrush( white );
			p.drawEllipse( QRectF( 19, 22, 26, 26 ) );
			p.drawChord( QRectF( 14, 50, 36, 26 ), 0, 180 * 16 );
			p.setBrush( QColor( 255, 200, 0 ) );
			p.drawChord( QRectF( 18, 10, 28, 26 ), 0, 180 * 16 );
			p.drawRoundedRect( QRectF( 14, 21, 36, 4.5 ), 2, 2 );
			p.setBrush( dark );
			p.drawEllipse( QPointF( 28, 33 ), 2.3, 2.6 );
			p.drawEllipse( QPointF( 36, 33 ), 2.3, 2.6 );
			p.setBrush( Qt::NoBrush );
			p.setPen( QPen( dark, 2, Qt::SolidLine, Qt::RoundCap ) );
			p.drawArc( QRectF( 27, 34, 10, 7 ), 200 * 16, 140 * 16 );
			break;
		}
		case 9: // scan dots: a ball of points
		{
			disc( QColor( 24, 28, 36 ) );
			p.setPen( Qt::NoPen );
			for ( int k = 0; k < 90; ++k )
			{
				// (a sphere's points, nearer ones bigger and brighter: a golden-angle spiral)
				const double z = 1.0 - 2.0 * ( k + 0.5 ) / 90.0, r = std::sqrt( 1.0 - z * z ), a = k * 2.39996;
				const double x = r * std::cos( a ), y = z;
				const double front = r * std::sin( a ); // -1 back .. 1 front
				QColor c = front > 0 ? accent.lighter( 120 ) : QColor( 200, 205, 215 );
				c.setAlpha( static_cast<int>( 110 + 145 * ( front + 1 ) / 2 ) );
				p.setBrush( c );
				p.drawEllipse( QPointF( 32 + 22 * x, 32 + 22 * y ), 1.2 + 1.0 * ( front + 1 ), 1.2 + 1.0 * ( front + 1 ) );
			}
			break;
		}
		default: // the monogram LC
		{
			disc( white );
			p.setBrush( Qt::NoBrush );
			p.setPen( QPen( accent, 4 ) );
			p.drawEllipse( QRectF( 3, 3, 58, 58 ) );
			letters( QStringLiteral( "LC" ), accent, 24 );
			break;
		}
	}
	return image;
}

QString Key( int style )
{
	return QString::fromLatin1( kStyles[std::max( 0, std::min( Count() - 1, style ) )].key );
}

QString Name( int style )
{
	return QString::fromLatin1( kStyles[std::max( 0, std::min( Count() - 1, style ) )].name );
}

QString Note( int style )
{
	return QString::fromLatin1( kStyles[std::max( 0, std::min( Count() - 1, style ) )].note );
}

int IndexOf( const QString& key )
{
	for ( int i = 0; i < Count(); ++i )
		if ( key.compare( QLatin1String( kStyles[i].key ), Qt::CaseInsensitive ) == 0 ) return i;
	return -1;
}

bool NewestFirst( const QString& key )
{
	return key == QLatin1String( "dashboard" );
}

QString BoxStyleSheet( const QString& key, const AiTheme::Theme& t )
{
	const QString frame = QStringLiteral( "border: 1px solid %1; border-radius: %2px; padding: 6px;" ).arg( t.line ).arg( t.radius );
	if ( key == QLatin1String( "terminal" ) )
		return QStringLiteral( "QTextBrowser { background: #0c0c0c; color: #d4d4d4; font-family: Consolas, 'Courier New'; font-size: 9pt; %1 }" ).arg( frame );
	if ( key == QLatin1String( "report" ) )
		return QStringLiteral( "QTextBrowser { background: #fbfaf5; color: #222222; font-family: Georgia, 'Times New Roman'; font-size: 10pt; %1 }" ).arg( frame );
	if ( key == QLatin1String( "compact" ) ) return QStringLiteral( "QTextBrowser { font-size: 8pt; }" );
	if ( key == QLatin1String( "large" ) ) return QStringLiteral( "QTextBrowser { font-size: 13pt; }" );
	if ( key == QLatin1String( "logbook" ) ) return QStringLiteral( "QTextBrowser { font-family: Consolas, 'Courier New'; font-size: 8pt; }" );
	return QString();
}

QString Html( const QString& key, const Message& m, int number, int base, const AiTheme::Theme& t )
{
	const Role    role = roleOf( m );
	const QString time = m.at.toString( QStringLiteral( "HH:mm" ) );
	const QString pics = pictures( m, base );
	const QString text = body( m );
	const QString colour = m.colour.isEmpty() ? t.accent : m.colour;
	const QString red = QStringLiteral( "#e5484d" );

	// ---- pictures alone: in every style a row of them ----
	if ( role == Pictures )
	{
		if ( key == QLatin1String( "bubbles" ) || key == QLatin1String( "telegram" ) )
			return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"4\"><tr><td width=\"20%\"></td><td align=\"right\">%1</td></tr></table>" ).arg( pics );
		return pics;
	}

	if ( key == QLatin1String( "bubbles" ) || key == QLatin1String( "telegram" ) )
	{
		const bool tg = key == QLatin1String( "telegram" );
		QString fill, ink;
		if ( role == User )
		{
			fill = tg ? ( t.dark ? QStringLiteral( "#2b5278" ) : QStringLiteral( "#e1ffc7" ) ) : t.accent;
			ink  = tg ? ( t.dark ? QStringLiteral( "#ffffff" ) : QStringLiteral( "#111111" ) ) : t.onAccent;
		}
		else
		{
			fill = tg ? ( t.dark ? QStringLiteral( "#182533" ) : QStringLiteral( "#ffffff" ) ) : t.cardAlt;
			ink  = t.text;
		}
		QString inside = role == Other ? QStringLiteral( "<span style=\"color:%1; font-weight:bold\">%2</span><br>" ).arg( colour, m.who.toHtmlEscaped() ) : QString();
		inside += role == User ? QStringLiteral( "<span style=\"color:%1\">%2</span>" ).arg( ink, text ) : text;
		if ( tg )
			inside += QStringLiteral( "<div align=\"right\" style=\"color:%1; font-size:7pt\">%2%3</div>" )
			              .arg( role == User ? ( t.dark ? QStringLiteral( "#9fc3e6" ) : QStringLiteral( "#5fa65b" ) ) : t.dim, time,
			                    role == User ? QStringLiteral( " ✓✓" ) : QString() );
		const QString bubble = QStringLiteral( "<td bgcolor=\"%1\">%2%3</td>" ).arg( fill, inside, pics );
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"8\" style=\"margin-top:6px\"><tr>%1</tr></table>" )
		    .arg( role == User ? QString( QStringLiteral( "<td width=\"22%\"></td>" ) + bubble ) : QString( bubble + QStringLiteral( "<td width=\"22%\"></td>" ) ) );
	}
	if ( key == QLatin1String( "teams" ) )
	{
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"5\" style=\"margin-top:8px\"><tr>"
		                       "<td width=\"36\" valign=\"top\"><img src=\"%1\" width=\"30\" height=\"30\"></td>"
		                       "<td valign=\"top\"><b>%2</b>&nbsp;&nbsp;<span style=\"color:%3; font-size:8pt\">%4</span><br>%5%6</td></tr></table>" )
		    .arg( AvatarUrl( m.who ), shown( m ).toHtmlEscaped(), t.dim, time, text, pics );
	}
	if ( key == QLatin1String( "agent" ) )
	{
		// a support chat: the agent's icon on the left with its name and "online", your messages on the right with yours
		if ( role == User )
			return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\" style=\"margin-top:10px\"><tr>"
			                       "<td width=\"18%\"></td>"
			                       "<td align=\"right\" valign=\"top\"><span style=\"color:%1; font-size:7pt\">%2 &middot; Read</span>"
			                       "<table align=\"right\" cellspacing=\"0\" cellpadding=\"9\"><tr><td bgcolor=\"%3\"><span style=\"color:%4\">%5</span>%6</td></tr></table></td>"
			                       "<td width=\"36\" valign=\"top\"><img src=\"%7\" width=\"30\" height=\"30\"></td></tr></table>" )
			    .arg( t.dim, time, t.accent, t.onAccent, esc( m.text ), pics, AvatarUrl( m.who ) );
		const QString name = role == Ai ? QStringLiteral( "Leica AI Agent" ) : m.who.toHtmlEscaped();
		const QString online = role == Ai ? QStringLiteral( " <span style=\"color:%1\">●</span> <span style=\"color:%2\">online</span>" ).arg( t.good, t.dim ) : QString();
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\" style=\"margin-top:10px\"><tr>"
		                       "<td width=\"36\" valign=\"top\"><img src=\"%1\" width=\"30\" height=\"30\"></td>"
		                       "<td valign=\"top\"><span style=\"font-size:8pt\"><b>%2</b>%3 <span style=\"color:%4\">&middot; %5</span></span>"
		                       "<table cellspacing=\"0\" cellpadding=\"9\"><tr><td bgcolor=\"%6\">%7%8</td></tr></table></td>"
		                       "<td width=\"18%\"></td></tr></table>" )
		    .arg( AvatarUrl( m.who ), name, online, t.dim, time, role == Other ? t.card : t.cardAlt, role == Ai ? text : esc( m.text ), pics );
	}
	if ( key == QLatin1String( "cards" ) )
	{
		const QString edge = role == User ? t.accent : role == Ai ? t.info : colour;
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"8\" style=\"margin-top:8px\"><tr>"
		                       "<td width=\"5\" bgcolor=\"%1\"></td><td bgcolor=\"%2\"><span style=\"color:%1; font-size:8pt; font-weight:bold\">%3</span><br>%4%5</td>"
		                       "</tr></table>" )
		    .arg( edge, t.card, shown( m ).toUpper().toHtmlEscaped(), text, pics );
	}
	if ( key == QLatin1String( "timeline" ) )
	{
		const QString dot = role == User ? t.accent : role == Ai ? t.info : colour;
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"4\" style=\"margin-top:4px\"><tr>"
		                       "<td width=\"44\" align=\"right\" valign=\"top\"><span style=\"color:%1; font-size:8pt\">%2</span></td>"
		                       "<td width=\"18\" align=\"center\" valign=\"top\"><span style=\"color:%3; font-size:12pt\">●</span></td>"
		                       "<td valign=\"top\"><b>%4</b><br>%5%6</td></tr></table>" )
		    .arg( t.dim, time, dot, shown( m ).toHtmlEscaped(), text, pics );
	}
	if ( key == QLatin1String( "terminal" ) )
	{
		if ( role == User ) return QStringLiteral( "<p style=\"margin-top:8px\"><span style=\"color:#3bd16f\">leica@ai:~$ </span><span style=\"color:#ffffff\">%1</span></p>%2" ).arg( esc( m.text ), pics );
		if ( role == Ai ) return QStringLiteral( "<div style=\"color:#d4d4d4\">%1</div>%2" ).arg( esc( m.text ), pics );
		const QString c = m.who.contains( QLatin1String( "fail" ), Qt::CaseInsensitive ) || m.who == QLatin1String( "Error" ) ? red : QStringLiteral( "#e5c07b" );
		return QStringLiteral( "<p><span style=\"color:%1\">[%2]</span> <span style=\"color:#b0b0b0\">%3</span></p>%4" ).arg( c, m.who.toLower().toHtmlEscaped(), esc( m.text ), pics );
	}
	if ( key == QLatin1String( "notebook" ) )
	{
		const bool in = role == User;
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"6\" style=\"margin-top:6px\"><tr>"
		                       "<td width=\"62\" valign=\"top\"><span style=\"color:%1; font-family:Consolas\">%2&nbsp;[%3]:</span></td>"
		                       "<td bgcolor=\"%4\">%5%6</td></tr></table>" )
		    .arg( in ? QStringLiteral( "#3b82f6" ) : role == Ai ? QStringLiteral( "#d6336c" ) : colour, in ? QStringLiteral( "In" ) : QStringLiteral( "Out" ) )
		    .arg( std::max( 1, number ) )
		    .arg( in ? t.cardAlt : t.panel, in ? QStringLiteral( "<span style=\"font-family:Consolas\">%1</span>" ).arg( esc( m.text ) ) : text, pics );
	}
	if ( key == QLatin1String( "memo" ) )
	{
		const QString head = role == User ? QStringLiteral( "<b>From:</b> You &nbsp; <b>To:</b> AI Assistant &nbsp; <span style=\"color:%1\">%2</span>" ).arg( t.dim, time )
		                                  : QStringLiteral( "<b>From:</b> %1 &nbsp; <b>To:</b> You &nbsp; <span style=\"color:%2\">%3</span>" ).arg( shown( m ).toHtmlEscaped(), t.dim, time );
		const QString sign = role == Ai ? QStringLiteral( "<p style=\"color:%1\"><i>- AI Assistant, Leica Cloud Mapper</i></p>" ).arg( t.dim ) : QString();
		return QStringLiteral( "<table width=\"100%\" border=\"1\" cellspacing=\"0\" cellpadding=\"8\" style=\"margin-top:8px; border-color:%1\"><tr><td>"
		                       "<span style=\"font-size:8pt\">%2</span><hr>%3%4%5</td></tr></table>" )
		    .arg( t.line, head, role == User ? QStringLiteral( "<b>Subject:</b> %1" ).arg( esc( m.text ) ) : text, pics, sign );
	}
	if ( key == QLatin1String( "report" ) )
	{
		if ( role == User ) return QStringLiteral( "<h3 style=\"margin-top:14px; color:#7a1020\">%1. %2</h3>%3" ).arg( std::max( 1, number ) ).arg( esc( m.text ), pics );
		if ( role == Ai ) return text + pics;
		return QStringLiteral( "<p style=\"color:#666666\"><i>%1: %2</i></p>%3" ).arg( m.who.toHtmlEscaped(), esc( m.text ), pics );
	}
	if ( key == QLatin1String( "compact" ) )
		return QStringLiteral( "<div><span style=\"color:%1\">%2</span> <b><span style=\"color:%3\">%4:</span></b> %5</div>%6" )
		    .arg( t.dim, time, role == User ? t.accent : colour, shown( m ).toHtmlEscaped(), oneLine( m ), pics );
	if ( key == QLatin1String( "large" ) )
		return QStringLiteral( "<p style=\"margin-top:16px\"><b><span style=\"color:%1\">%2</span></b></p><div style=\"line-height:150%\">%3</div>%4" )
		    .arg( colour, shown( m ).toHtmlEscaped(), text, pics );
	if ( key == QLatin1String( "minimal" ) )
	{
		if ( role == User ) return QStringLiteral( "%1<p style=\"margin-top:10px\"><b>%2</b></p>%3" ).arg( number > 1 ? QStringLiteral( "<hr>" ) : QString(), esc( m.text ), pics );
		if ( role == Ai ) return text + pics;
		return QStringLiteral( "<p style=\"color:%1\">%2</p>%3" ).arg( t.dim, esc( m.text ), pics );
	}
	if ( key == QLatin1String( "kanban" ) )
	{
		const int column = role == User ? 0 : role == Ai ? 2 : 1;
		static const char* titles[] = { "ASKED", "RUNNING", "DONE" };
		QString cells;
		for ( int c = 0; c < 3; ++c )
			cells += c == column ? QStringLiteral( "<td width=\"33%\" bgcolor=\"%1\" valign=\"top\"><span style=\"color:%2; font-size:7pt; font-weight:bold\">%3 &middot; %4</span><br>%5%6</td>" )
			                           .arg( t.card, c == 2 ? t.good : c == 1 ? t.warn : t.accent, QString::fromLatin1( titles[c] ), time,
			                                 column == 2 ? text : esc( m.text ), pics )
			                     : QStringLiteral( "<td width=\"33%\"></td>" );
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"4\" cellpadding=\"6\"><tr>%1</tr></table>" ).arg( cells );
	}
	if ( key == QLatin1String( "checklist" ) )
	{
		if ( role == User ) return QStringLiteral( "<p style=\"margin-top:10px\"><span style=\"color:%1; font-size:12pt\">☑</span> <b>%2</b> <span style=\"color:%3; font-size:8pt\">%4</span></p>%5" )
		                        .arg( t.good, esc( m.text ), t.dim, time, pics );
		const bool bad = m.who.contains( QLatin1String( "fail" ), Qt::CaseInsensitive ) || m.who == QLatin1String( "Error" );
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\"><tr><td width=\"26\"></td><td>%1%2%3</td></tr></table>" )
		    .arg( bad ? QStringLiteral( "<span style=\"color:%1\">☒ </span>" ).arg( red ) : QString(), role == Ai ? text : esc( m.text ), pics );
	}
	if ( key == QLatin1String( "logbook" ) )
	{
		return QStringLiteral( "<table width=\"100%\" border=\"1\" cellspacing=\"0\" cellpadding=\"4\" style=\"border-color:%1\"><tr>"
		                       "<td width=\"74\">%2</td><td width=\"40\">%3</td><td width=\"78\"><b>%4</b></td><td>%5%6</td></tr></table>" )
		    .arg( t.line, m.at.toString( QStringLiteral( "dd MMM yy" ) ), time, shown( m ).toHtmlEscaped(), oneLine( m ), pics );
	}
	if ( key == QLatin1String( "qa" ) )
	{
		if ( role == User ) return QStringLiteral( "<p style=\"margin-top:14px; font-size:12pt\"><b><span style=\"color:%1\">Q.</span> %2</b></p>%3" ).arg( t.accent, esc( m.text ), pics );
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\"><tr><td width=\"24\" valign=\"top\"><b><span style=\"color:%1\">A.</span></b></td><td>%2%3</td></tr></table>" )
		    .arg( role == Ai ? t.good : colour, role == Ai ? text : QStringLiteral( "<i>%1</i>" ).arg( esc( m.text ) ), pics );
	}
	if ( key == QLatin1String( "threads" ) )
	{
		if ( role == User ) return QStringLiteral( "<p style=\"margin-top:12px\"><span style=\"color:%1\">●</span> <b>%2</b> <span style=\"color:%3; font-size:8pt\">%4</span></p>%5" )
		                        .arg( t.accent, esc( m.text ), t.dim, time, pics );
		return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\"><tr><td width=\"30\" align=\"right\" valign=\"top\"><span style=\"color:%1\">↳</span></td>"
		                       "<td><span style=\"color:%2; font-size:8pt\">%3</span><br>%4%5</td></tr></table>" )
		    .arg( t.dim, colour, shown( m ).toHtmlEscaped(), role == Ai ? text : esc( m.text ), pics );
	}
	if ( key == QLatin1String( "dashboard" ) )
	{
		// (newest first: the first one drawn is 'number' 0 - the latest answer as a big card)
		if ( number == 0 )
			return QStringLiteral( "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"12\"><tr><td bgcolor=\"%1\">"
			                       "<span style=\"color:%2; font-size:8pt; font-weight:bold\">LATEST &middot; %3 &middot; %4</span><br>"
			                       "<span style=\"font-size:12pt\">%5</span>%6</td></tr></table><p style=\"color:%7; font-size:8pt; margin-top:10px\">EARLIER</p>" )
			    .arg( t.card, t.accent, shown( m ).toUpper().toHtmlEscaped(), time, text, pics, t.dim );
		return QStringLiteral( "<div style=\"font-size:8pt\"><span style=\"color:%1\">%2</span> <b>%3:</b> %4</div>%5" )
		    .arg( t.dim, time, shown( m ).toHtmlEscaped(), oneLine( m ), pics );
	}
	// classic (and the text kept under the step report)
	return QStringLiteral( "<p style=\"margin-top:10px\"><b><span style=\"color:%1\">%2</span></b></p>%3%4" ).arg( colour, m.who.toHtmlEscaped(), text, pics );
}
}
