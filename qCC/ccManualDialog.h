#ifndef CCMANUALDIALOG_H
#define CCMANUALDIALOG_H

#include <QDialog>

class QTabWidget;

class ccManualDialog : public QDialog
{
	Q_OBJECT

public:
	explicit ccManualDialog(QWidget* parent = nullptr);
	~ccManualDialog() override = default;

private:
	void setupTabs(QTabWidget* tabWidget);
};

#endif // CCMANUALDIALOG_H
