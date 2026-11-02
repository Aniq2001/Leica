// Leica Cloud Mapper AI plugin
// How the AI opens in Leica - see ccAiLauncher.h. The launchers are small frameless windows owned by Leica's window (above
// it, minimised with it, moved with it) rather than children of the 3D view: the view is drawn by OpenGL and a child widget
// over it is not always shown

#include "ccAiLauncher.h"

#include "ccAiTheme.h"
#include "ccAniqAIDlg.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDockWidget>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace
{
	const Qt::WindowFlags kFloat = Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint;

	QColor accent()
	{
		return QColor( AiTheme::Current().accent );
	}

	//! a four-pointed sparkle (the AI's mark)
	void sparkle( QPainter& p, const QPointF& c, double r, const QColor& colour )
	{
		QPainterPath path;
		path.moveTo( c.x(), c.y() - r );
		path.quadTo( c.x(), c.y(), c.x() + r, c.y() );
		path.quadTo( c.x(), c.y(), c.x(), c.y() + r );
		path.quadTo( c.x(), c.y(), c.x() - r, c.y() );
		path.quadTo( c.x(), c.y(), c.x(), c.y() - r );
		p.setPen( Qt::NoPen );
		p.setBrush( colour );
		p.drawPath( path );
	}

	//! a soft shadow round a rounded rectangle (rings of fading black)
	void shadow( QPainter& p, const QRectF& r, double radius, int spread = 10 )
	{
		p.setPen( Qt::NoPen );
		for ( int k = spread; k > 0; --k )
		{
			p.setBrush( QColor( 0, 0, 0, static_cast<int>( 6 + 2.0 * ( spread - k ) ) ) );
			p.drawRoundedRect( r.adjusted( -k, -k + 4, k, k + 4 ), radius + k, radius + k );
		}
	}

	//! the round chat button (and its badge)
	class RoundButton : public QWidget
	{
	public:
		std::function<void()>              clicked;
		std::function<void( const QPoint& )> menu;
		int unread = 0;
		RoundButton( QWidget* owner ) : QWidget( owner, kFloat )
		{
			setAttribute( Qt::WA_TranslucentBackground );
			setAttribute( Qt::WA_ShowWithoutActivating );
			setAttribute( Qt::WA_Hover );
			setFixedSize( 84, 84 );
			setCursor( Qt::PointingHandCursor );
			setToolTip( QStringLiteral( "Leica AI - click to chat\nRight-click: change how the AI opens" ) );
		}

	protected:
		void paintEvent( QPaintEvent* ) override
		{
			QPainter p( this );
			p.setRenderHint( QPainter::Antialiasing, true );
			const QRectF disc( 14, 12, 56, 56 );
			shadow( p, disc, 28, 9 );
			p.setBrush( underMouse() ? accent().lighter( 115 ) : accent() );
			p.setPen( QPen( Qt::white, 3 ) );
			p.drawEllipse( disc );
			// a speech bubble with three dots
			const QPointF c = disc.center();
			p.setPen( Qt::NoPen );
			p.setBrush( Qt::white );
			p.drawRoundedRect( QRectF( c.x() - 15, c.y() - 12, 30, 21 ), 8, 8 );
			p.drawPolygon( QPolygonF( { QPointF( c.x() - 9, c.y() + 7 ), QPointF( c.x() - 12, c.y() + 15 ), QPointF( c.x() - 2, c.y() + 8 ) } ) );
			p.setBrush( accent() );
			for ( int k = -1; k <= 1; ++k ) p.drawEllipse( QPointF( c.x() + k * 8, c.y() - 1.5 ), 2.6, 2.6 );
			if ( unread > 0 )
			{
				const QRectF b( 52, 6, 24, 24 );
				p.setBrush( Qt::white );
				p.setPen( QPen( accent(), 2 ) );
				p.drawEllipse( b );
				QFont f( "Segoe UI" );
				f.setPixelSize( 13 );
				f.setBold( true );
				p.setFont( f );
				p.setPen( accent() );
				p.drawText( b, Qt::AlignCenter, unread > 9 ? QStringLiteral( "9+" ) : QString::number( unread ) );
			}
		}
		void mouseReleaseEvent( QMouseEvent* e ) override
		{
			if ( e->button() == Qt::LeftButton && clicked ) clicked();
		}
		void contextMenuEvent( QContextMenuEvent* e ) override
		{
			if ( menu ) menu( e->globalPos() );
		}
		void enterEvent( QEnterEvent* ) override { update(); }
		void leaveEvent( QEvent* ) override { update(); }
	};

	//! the red tab on the right edge, its words up the tab
	class SideTab : public QWidget
	{
	public:
		std::function<void()>              clicked;
		std::function<void( const QPoint& )> menu;
		int unread = 0;
		SideTab( QWidget* owner ) : QWidget( owner, kFloat )
		{
			setAttribute( Qt::WA_TranslucentBackground );
			setAttribute( Qt::WA_ShowWithoutActivating );
			setAttribute( Qt::WA_Hover );
			setFixedSize( 40, 210 );
			setCursor( Qt::PointingHandCursor );
			setToolTip( QStringLiteral( "AI Assistant - click to open or close\nRight-click: change how the AI opens" ) );
		}

	protected:
		void paintEvent( QPaintEvent* ) override
		{
			QPainter p( this );
			p.setRenderHint( QPainter::Antialiasing, true );
			QPainterPath path;
			path.addRoundedRect( QRectF( 0, 0, width() + 12, height() ), 12, 12 );
			p.setPen( Qt::NoPen );
			p.setBrush( underMouse() ? accent().lighter( 115 ) : accent() );
			p.drawPath( path );
			sparkle( p, QPointF( width() / 2.0, height() - 24 ), 10, Qt::white );
			p.save();
			p.translate( width() / 2.0 + 6, height() - 44 );
			p.rotate( -90 );
			QFont f( "Segoe UI" );
			f.setPixelSize( 14 );
			f.setBold( true );
			f.setLetterSpacing( QFont::AbsoluteSpacing, 1.5 );
			p.setFont( f );
			p.setPen( Qt::white );
			p.drawText( QPointF( 0, 0 ), QStringLiteral( "AI ASSISTANT" ) );
			p.restore();
			if ( unread > 0 )
			{
				p.setBrush( Qt::white );
				p.drawEllipse( QRectF( width() / 2.0 - 6, 8, 12, 12 ) );
			}
		}
		void mouseReleaseEvent( QMouseEvent* e ) override
		{
			if ( e->button() == Qt::LeftButton && clicked ) clicked();
		}
		void contextMenuEvent( QContextMenuEvent* e ) override
		{
			if ( menu ) menu( e->globalPos() );
		}
		void enterEvent( QEnterEvent* ) override { update(); }
		void leaveEvent( QEvent* ) override { update(); }
	};

	const char* kChip = "QPushButton { background: white; color: %1; border: 2px solid %1; border-radius: 14px; padding: 4px 12px; font-size: 9pt; }"
	                    "QPushButton:hover { background: %1; color: white; }";

	//! the greeting card over the button: hello, what it does, three quick jobs
	class GreetingCard : public QWidget
	{
	public:
		GreetingCard( QWidget* owner, const QList<QPair<QString, QString>>& jobs, std::function<void( const QString& )> run ) : QWidget( owner, kFloat )
		{
			setAttribute( Qt::WA_TranslucentBackground );
			setAttribute( Qt::WA_ShowWithoutActivating );
			setFixedSize( 390, 190 );
			QVBoxLayout* v = new QVBoxLayout( this );
			v->setContentsMargins( 30, 22, 26, 26 );
			QHBoxLayout* top = new QHBoxLayout;
			QLabel* hello = new QLabel( QStringLiteral( "<span style='font-size:13pt; font-weight:bold; color:#202024'>Hi, I'm Leica AI</span>"
			                                            "&nbsp;&nbsp;<span style='color:#1f9d55'>●</span> <span style='color:#808088'>online</span>" ),
			                            this );
			top->addWidget( hello, 1 );
			QToolButton* closeButton = new QToolButton( this );
			closeButton->setText( QStringLiteral( "×" ) );
			closeButton->setAutoRaise( true );
			closeButton->setStyleSheet( QStringLiteral( "QToolButton { color: #888; font-size: 14pt; border: none; } QToolButton:hover { color: #222; }" ) );
			connect( closeButton, &QToolButton::clicked, this, &QWidget::close );
			top->addWidget( closeButton );
			v->addLayout( top );
			QLabel* what = new QLabel( QStringLiteral( "I can make DTMs, outline buildings, draw floor plans and build 3D models. "
			                                           "Ask me anything about your scan." ),
			                           this );
			what->setWordWrap( true );
			what->setStyleSheet( QStringLiteral( "color: #46464e; font-size: 9pt;" ) );
			v->addWidget( what );
			QHBoxLayout* chips = new QHBoxLayout;
			for ( int i = 0; i < jobs.size() && i < 3; ++i )
			{
				QPushButton* chip = new QPushButton( jobs[i].first, this );
				chip->setCursor( Qt::PointingHandCursor );
				chip->setStyleSheet( QString::fromLatin1( kChip ).arg( AiTheme::Current().accent ) );
				const QString prompt = jobs[i].second;
				connect( chip, &QPushButton::clicked, this, [this, run, prompt]() { close(); run( prompt ); } );
				chips->addWidget( chip );
			}
			chips->addStretch( 1 );
			v->addLayout( chips );
		}

	protected:
		void paintEvent( QPaintEvent* ) override
		{
			QPainter p( this );
			p.setRenderHint( QPainter::Antialiasing, true );
			const QRectF card( 12, 8, width() - 24, height() - 24 );
			shadow( p, card, 16, 9 );
			p.setBrush( Qt::white );
			p.drawRoundedRect( card, 16, 16 );
			p.setBrush( accent() );
			p.drawRoundedRect( QRectF( card.left(), card.top() + 18, 4, 30 ), 2, 2 );
		}
	};

	//! the box to ask in, with the quick jobs under it (filtered as one types): the command bar (Ctrl+K) and Ask AI's box
	class AskBox : public QWidget
	{
	public:
		AskBox( QWidget* owner, const QList<QPair<QString, QString>>& jobs, std::function<void( const QString& )> run, bool command )
		    : QWidget( owner, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint ), m_jobs( jobs ), m_run( run )
		{
			setAttribute( Qt::WA_TranslucentBackground );
			setAttribute( Qt::WA_DeleteOnClose );
			setFixedWidth( command ? 660 : 470 );
			QVBoxLayout* outer = new QVBoxLayout( this );
			outer->setContentsMargins( 14, 10, 14, 18 );
			QFrame* frame = new QFrame( this );
			frame->setObjectName( "lcmAskFrame" );
			const QString a = AiTheme::Current().accent;
			frame->setStyleSheet( QStringLiteral(
			    "#lcmAskFrame { background: white; border-radius: 12px; }"
			    "QLineEdit { border: 2px solid %1; border-radius: 10px; padding: 8px 10px; font-size: 11pt; color: #202024; background: #f7f7f9; }"
			    "QLabel { color: #8a8a94; font-size: 8pt; font-weight: bold; }"
			    "QListWidget { border: none; background: white; font-size: 10pt; color: #202024; outline: none; }"
			    "QListWidget::item { padding: 7px 6px; border-radius: 6px; }"
			    "QListWidget::item:selected { background: %2; color: #202024; }"
			    "QListWidget::item:hover { background: #f2f2f5; }" )
			                         .arg( a, QColor( a ).lighter( 185 ).name() ) );
			QVBoxLayout* v = new QVBoxLayout( frame );
			v->setContentsMargins( 12, 12, 12, 10 );
			m_edit = new QLineEdit( frame );
			m_edit->setPlaceholderText( command ? QStringLiteral( "Ask Leica AI or type a command...          Ctrl+K" )
			                                    : QStringLiteral( "Ask anything about this scan..." ) );
			v->addWidget( m_edit );
			QLabel* head = new QLabel( command ? QStringLiteral( "JOBS" ) : QStringLiteral( "SUGGESTED" ), frame );
			v->addWidget( head );
			m_list = new QListWidget( frame );
			m_list->setFocusPolicy( Qt::NoFocus );
			m_list->setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
			v->addWidget( m_list );
			outer->addWidget( frame );
			m_edit->installEventFilter( this );
			connect( m_edit, &QLineEdit::textChanged, this, [this]( const QString& ) { fill(); } );
			connect( m_edit, &QLineEdit::returnPressed, this, [this]() { go( m_list->currentItem() ); } );
			connect( m_list, &QListWidget::itemClicked, this, [this]( QListWidgetItem* item ) { go( item ); } );
			fill();
		}
		void popupAt( const QPoint& topLeft )
		{
			move( topLeft );
			show();
			m_edit->setFocus();
		}

	protected:
		bool eventFilter( QObject* watched, QEvent* event ) override
		{
			if ( watched == m_edit && event->type() == QEvent::KeyPress )
			{
				const int key = static_cast<QKeyEvent*>( event )->key();
				if ( key == Qt::Key_Down || key == Qt::Key_Up )
				{
					const int n = m_list->count();
					if ( n > 0 ) m_list->setCurrentRow( ( m_list->currentRow() + ( key == Qt::Key_Down ? 1 : n - 1 ) ) % n );
					return true;
				}
			}
			return QWidget::eventFilter( watched, event );
		}

	private:
		void fill()
		{
			m_list->clear();
			const QString typed = m_edit->text().trimmed();
			if ( !typed.isEmpty() )
			{
				QListWidgetItem* item = new QListWidgetItem( QStringLiteral( "✦  Ask Leica AI:  \"%1\"" ).arg( typed ), m_list );
				item->setData( Qt::UserRole, typed );
			}
			for ( const auto& job : m_jobs )
			{
				if ( !typed.isEmpty() && !job.first.contains( typed, Qt::CaseInsensitive ) && !job.second.contains( typed, Qt::CaseInsensitive ) ) continue;
				QListWidgetItem* item = new QListWidgetItem( QStringLiteral( "✦  %1" ).arg( job.first ), m_list );
				item->setData( Qt::UserRole, job.second );
				item->setToolTip( job.second );
			}
			if ( m_list->count() > 0 ) m_list->setCurrentRow( 0 );
			const int rows = std::min( 7, std::max( 1, m_list->count() ) );
			m_list->setFixedHeight( rows * 36 + 6 );
			adjustSize();
		}
		void go( QListWidgetItem* item )
		{
			const QString prompt = item ? item->data( Qt::UserRole ).toString() : m_edit->text().trimmed();
			if ( prompt.isEmpty() ) return;
			close();
			m_run( prompt );
		}
		QList<QPair<QString, QString>>       m_jobs;
		std::function<void( const QString& )> m_run;
		QLineEdit*   m_edit = nullptr;
		QListWidget* m_list = nullptr;
	};
}

QString AiLauncher::ModeName( int mode )
{
	static const char* names[] = { "Docked panel (as before)", "Floating chat button (Shopee style)", "Round button with a greeting",
	                               "Tab on the right edge", "Ask AI button in the toolbar", "Command bar only (Ctrl+K)" };
	return QString::fromLatin1( names[std::max( 0, std::min( ModeCount() - 1, mode ) )] );
}

int AiLauncher::SavedMode()
{
	return std::max( 0, std::min( ModeCount() - 1, QSettings().value( "qAniqAI/launcher", 0 ).toInt() ) );
}

void AiLauncher::AddModeEntries( QMenu* menu, std::function<void( int )> chosen )
{
	const int current = SavedMode();
	for ( int m = 0; m < ModeCount(); ++m )
	{
		QAction* a = menu->addAction( QStringLiteral( "%1.  %2" ).arg( m + 1 ).arg( ModeName( m ) ) );
		a->setCheckable( true );
		a->setChecked( m == current );
		QObject::connect( a, &QAction::triggered, menu, [chosen, m]() { chosen( m ); } );
	}
	menu->addSeparator();
	QAction* hint = menu->addAction( QStringLiteral( "Ctrl+K opens the command bar in every way" ) );
	hint->setEnabled( false );
}

AiLauncher::AiLauncher( QMainWindow* window, ccAniqAIDlg* dialog ) : QObject( window ), m_window( window ), m_dialog( dialog )
{
	if ( m_window )
	{
		m_window->installEventFilter( this );
		if ( QWidget* central = m_window->centralWidget() ) central->installEventFilter( this );
		QShortcut* command = new QShortcut( QKeySequence( Qt::CTRL | Qt::Key_K ), m_window );
		command->setContext( Qt::ApplicationShortcut );
		connect( command, &QShortcut::activated, this, [this]() { showCommandBar(); } );
	}
}

AiLauncher::~AiLauncher()
{
	clear();
}

QDockWidget* AiLauncher::dock() const
{
	return m_window ? m_window->findChild<QDockWidget*>( QStringLiteral( "LeicaAIDock" ) ) : nullptr;
}

bool AiLauncher::panelOpen() const
{
	const QDockWidget* d = dock();
	return d && d->isVisible();
}

QRect AiLauncher::viewRect() const
{
	QWidget* central = m_window ? m_window->centralWidget() : nullptr;
	if ( !central ) return QRect();
	return QRect( central->mapToGlobal( QPoint( 0, 0 ) ), central->size() );
}

void AiLauncher::clear()
{
	for ( QPointer<QWidget>* w : { &m_button, &m_card, &m_tab } )
		if ( *w ) ( *w )->deleteLater();
	if ( m_pillBar && m_pillAction ) m_pillBar->removeAction( m_pillAction );
	if ( m_pill ) m_pill->deleteLater();
	m_pillAction = nullptr;
}

void AiLauncher::setMode( int mode, bool store )
{
	mode = std::max( 0, std::min( ModeCount() - 1, mode ) );
	clear();
	m_mode = mode;
	if ( store ) QSettings().setValue( "qAniqAI/launcher", mode );
	if ( !m_window ) return;
	auto menu = [this]( const QPoint& at ) { modeMenuAt( at ); };
	if ( mode == Floating || mode == Greeting )
	{
		RoundButton* button = new RoundButton( m_window );
		button->clicked = [this]() { togglePanel(); };
		button->menu    = menu;
		button->unread  = m_unread;
		m_button = button;
		if ( mode == Greeting && !m_greeted )
		{
			m_greeted = true;
			m_card    = new GreetingCard( m_window, m_dialog->quickPrompts(), [this]( const QString& p ) { ask( p ); } );
		}
	}
	else if ( mode == EdgeTab )
	{
		SideTab* tab = new SideTab( m_window );
		tab->clicked = [this]() { togglePanel(); };
		tab->menu    = menu;
		tab->unread  = m_unread;
		m_tab = tab;
	}
	else if ( mode == AskAi )
	{
		// beside the AI button in its toolbar
		for ( QToolBar* bar : m_window->findChildren<QToolBar*>() )
		{
			const QList<QAction*> actions = bar->actions();
			for ( int i = 0; i < actions.size() && !m_pillAction; ++i )
			{
				if ( actions[i]->text() != QLatin1String( "AI Assistant" ) ) continue;
				QToolButton* pill = new QToolButton( bar );
				pill->setText( QStringLiteral( "✦ Ask AI" ) );
				pill->setCursor( Qt::PointingHandCursor );
				pill->setToolTip( QStringLiteral( "Ask Leica AI (Ctrl+K)\nRight-click: change how the AI opens" ) );
				pill->setContextMenuPolicy( Qt::CustomContextMenu );
				pill->setStyleSheet( QStringLiteral( "QToolButton { background: %1; color: white; border: none; border-radius: 12px; padding: 3px 14px; "
				                                     "font-weight: bold; } QToolButton:hover { background: %2; }" )
				                         .arg( AiTheme::Current().accent, AiTheme::Current().accentHover ) );
				connect( pill, &QToolButton::clicked, this, [this]() { showAskBox(); } );
				connect( pill, &QToolButton::customContextMenuRequested, this, [this, pill]( const QPoint& p ) { modeMenuAt( pill->mapToGlobal( p ) ); } );
				m_pillAction = i + 1 < actions.size() ? bar->insertWidget( actions[i + 1], pill ) : bar->addWidget( pill );
				m_pill       = pill;
				m_pillBar    = bar;
			}
			if ( m_pillAction ) break;
		}
	}
	// (the panel docked again when it no longer pops up over the button)
	if ( QDockWidget* d = dock() )
		if ( d->isFloating() && mode != Floating && mode != Greeting ) d->setFloating( false );
	place();
	if ( m_card ) QTimer::singleShot( 1500, m_card, [this]() { place(); if ( m_card && !panelOpen() ) m_card->show(); } );
}

void AiLauncher::place()
{
	const QRect v = viewRect();
	if ( v.isEmpty() || !m_window->isVisible() || m_window->isMinimized() )
	{
		for ( QPointer<QWidget>* w : { &m_button, &m_tab } )
			if ( *w ) ( *w )->hide();
		return;
	}
	if ( m_button )
	{
		m_button->move( v.right() - m_button->width() - 14, v.bottom() - m_button->height() - 14 );
		m_button->show();
		m_button->raise();
	}
	if ( m_card && m_button ) m_card->move( v.right() - m_card->width() - 18, m_button->y() - m_card->height() + 6 );
	if ( m_tab )
	{
		m_tab->move( v.right() - m_tab->width() + 1, v.center().y() - m_tab->height() / 2 );
		m_tab->show();
		m_tab->raise();
	}
}

void AiLauncher::openPanel()
{
	if ( !m_dialog ) return;
	m_dialog->showDocked();
	QDockWidget* d = dock();
	if ( d && ( m_mode == Floating || m_mode == Greeting ) && m_button )
	{
		// popping up over the button, like a shop's chat
		const QRect v = viewRect();
		const int   w = 450, h = std::min( 680, std::max( 420, v.height() - 110 ) );
		d->setFloating( true );
		d->setGeometry( m_button->geometry().right() - 14 - w, m_button->y() - h + 4, w, h );
	}
	else if ( d && d->isFloating() && m_mode != Docked )
	{
		d->setFloating( false );
	}
	if ( m_card ) m_card->close();
	m_unread = 0;
	if ( RoundButton* b = dynamic_cast<RoundButton*>( m_button.data() ) ) { b->unread = 0; b->update(); }
	if ( SideTab* t = dynamic_cast<SideTab*>( m_tab.data() ) ) { t->unread = 0; t->update(); }
	m_dialog->focusPrompt();
}

void AiLauncher::togglePanel()
{
	if ( panelOpen() )
	{
		if ( QDockWidget* d = dock() ) d->hide();
		return;
	}
	openPanel();
}

void AiLauncher::ask( const QString& prompt )
{
	openPanel();
	if ( m_dialog ) m_dialog->askNow( prompt );
}

void AiLauncher::noteAnswer()
{
	if ( panelOpen() ) return;
	++m_unread;
	if ( RoundButton* b = dynamic_cast<RoundButton*>( m_button.data() ) ) { b->unread = m_unread; b->update(); }
	if ( SideTab* t = dynamic_cast<SideTab*>( m_tab.data() ) ) { t->unread = m_unread; t->update(); }
}

void AiLauncher::showCommandBar()
{
	if ( !m_window || !m_dialog ) return;
	AskBox* box = new AskBox( m_window, m_dialog->quickPrompts(), [this]( const QString& p ) { ask( p ); }, true );
	const QRect v = viewRect().isEmpty() ? m_window->geometry() : viewRect();
	box->popupAt( QPoint( v.center().x() - box->width() / 2, v.top() + 60 ) );
}

void AiLauncher::showAskBox()
{
	if ( !m_pill || !m_dialog ) return;
	AskBox* box = new AskBox( m_window, m_dialog->quickPrompts(), [this]( const QString& p ) { ask( p ); }, false );
	box->popupAt( m_pill->mapToGlobal( QPoint( m_pill->width() / 2 - box->width() / 2, m_pill->height() ) ) );
}

void AiLauncher::modeMenuAt( const QPoint& global )
{
	QMenu menu;
	QAction* heading = menu.addAction( QStringLiteral( "How the AI opens:" ) );
	heading->setEnabled( false );
	AddModeEntries( &menu, [this]( int m ) { QTimer::singleShot( 0, this, [this, m]() { setMode( m ); } ); } );
	menu.exec( global );
}

bool AiLauncher::eventFilter( QObject* watched, QEvent* event )
{
	switch ( event->type() )
	{
		case QEvent::Move:
		case QEvent::Resize:
		case QEvent::Show:
		case QEvent::WindowStateChange:
			QTimer::singleShot( 0, this, [this]() { place(); } );
			break;
		default:
			break;
	}
	return QObject::eventFilter( watched, event );
}
