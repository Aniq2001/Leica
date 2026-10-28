#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - the "step report" style of the assistant panel   #
//##########################################################################
//
// Each request the AI runs becomes a step: a card with what was asked, the settings used, the result (its numbers,
// a picture, the files), Undo and Show in 3D; a step that fails says why, in plain words, and what to try instead; a
// step that runs shows its stages. The day's steps are kept in Documents\Leica Cloud Mapper\AI runs\steps <date>.json
// and exported as a one-page PDF report (with the day's prompt count, for the user's daily report). The classic text
// chat is kept beside it (Settings > Chat style).

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QStringList>
#include <QWidget>

#include <vector>

class QLabel;
class QPainter;
class QPdfWriter;
class QVBoxLayout;
class QScrollArea;

namespace StepReport
{
	//! One request the AI ran (or answered, or is waiting to run)
	struct Step
	{
		enum State
		{
			Running,
			Done,
			Failed,
			Cancelled,
			Undone,
			Waiting, //!< described, waiting for Run (when actions do not run straight away)
			Answer   //!< answered in words, nothing run
		};
		int         request    = 0; //!< the typed request it belongs to
		QString     scan;           //!< the cloud it worked on
		qint64      scanPoints = 0;
		QString     asked;          //!< what was typed
		QString     title;          //!< "DSM to DTM"
		QString     operation;
		QJsonObject action;
		QDateTime   started;
		qint64      ms         = 0;
		State       state      = Running;
		QStringList stages;         //!< what it did, step by step (the progress window's texts)
		QString     report;         //!< the full report
		QString     error;          //!< why it failed
		QString     note;           //!< the AI's own words (Gemini's summary or answer)
		QStringList files;          //!< the files it saved
		QString     undoLabel;      //!< its line on the Undo list (empty: nothing to undo)
		QList<unsigned> results;    //!< the entities it added (this session only)
		bool        expanded   = false;
	};

	//! The panel: today's steps, grouped by scan
	class View : public QWidget
	{
		Q_OBJECT

	public:
		explicit View( QWidget* parent = nullptr );

		// ---- fed by the assistant, as things happen ----
		void asked( const QString& text, const QString& scan, qint64 points );
		//! The pictures the user sent with the request just asked (saved files): shown on the card it makes, and in the report
		void pictures( const QStringList& files ) { m_lastPictures = files; }
		void started( const QJsonObject& action, const QString& title, const QString& scan, qint64 points );
		void stage( const QString& text );
		void finished( const QString& report, const QList<unsigned>& results, const QString& undoLabel );
		void failed( const QString& error, bool cancelled );
		void waiting( const QJsonObject& action, const QString& title, const QString& description, const QString& scan, qint64 points );
		void assistant( const QString& text );
		void undone( const QString& label );
		void redone( const QString& label );
		void setUndoTop( const QString& label );
		void setReportName( const QString& name ) { m_reportName = name; }
		//! Takes the colours of the theme in use again (Settings > Style) and redraws the cards
		void applyTheme();

		//! The day's report as a PDF (Documents\Leica Cloud Mapper\Reports); its path, or empty with 'error'
		QString exportPdf( QString& error );
		//! The report's first page as a picture (to look at it where there is no PDF viewer); its path, or empty
		QString exportPng( const QString& path );
		const std::vector<Step>& steps() const { return m_steps; }

		//! A friendly name for an operation ("dsm_to_dtm" -> "DSM to DTM")
		static QString titleFor( const QJsonObject& action, const QString& asked );

	signals:
		void undoRequested();
		void runRequested( const QString& request ); //!< a suggestion or "Try again": typed for the user
		void runWaitingRequested();                  //!< Run on a step waiting for it
		void showRequested( const QList<unsigned>& ids );
		void reportMade( const QString& path );

	private:
		//! The report's pages ('writer': the PDF, null: one page of a picture)
		void paintReport( QPainter& p, int W, int H, QPdfWriter* writer );
		void rebuild();
		void save() const;
		void load();
		QWidget* card( int index );
		QWidget* runningBody( const Step& s );
		QWidget* failedBody( const Step& s );
		QWidget* doneBody( const Step& s, bool full );
		QPixmap  thumbnail( const QString& path, int w, int h );
		Step*    current();
		QString  dayFile() const;

		std::vector<Step> m_steps;
		int               m_request = 0;
		QString           m_lastAsked;
		QStringList       m_lastPictures; //!< the pictures sent with it
		QString           m_lastScan;
		qint64            m_lastPoints = 0;
		QString           m_undoTop;
		QString           m_reportName;
		QDate             m_day;
		QHash<QString, QPixmap> m_thumbs;

		QLabel*      m_sub     = nullptr;
		QLabel*      m_summary = nullptr;
		QScrollArea* m_scroll  = nullptr;
		QWidget*     m_cards   = nullptr;
		QVBoxLayout* m_list    = nullptr;
		QPointer<QWidget> m_lastCard; //!< the last step's card: a running job's next stage redraws only it
	};

	//! Today's prompts in the AI's log (Documents\Leica Cloud Mapper\AI prompts.csv): typed in Leica, single tests,
	//! automatic test runs
	struct PromptCount
	{
		int app = 0, test = 0, autoTest = 0;
		int buttons = 0; //!< quick-job buttons and the tool search's AI jobs (not typed)
	};
	PromptCount promptsOn( const QDate& day );
}
