/******************************************************************************\
 * Dream, editor for the settings file of the program. It covers the options of
 * the command line and, on request, every other entry of the file.
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
\******************************************************************************/

#ifndef SETTINGSFILEDLG_H_INCLUDED
#define SETTINGSFILEDLG_H_INCLUDED

#include <QDialog>
#include <QMap>
#include <QPair>
#include "../util/Settings.h"

class CDRMTransceiverInterface;
class QAction;
class QCheckBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

class SettingsFileDlg : public QDialog
{
    Q_OBJECT

public:
    SettingsFileDlg(CDRMTransceiverInterface& trx, CSettings& Settings, QWidget* parent = nullptr);

    /* Adds the menu entry which opens this dialog */
    static QAction* addToMenu(QMenu* menu, CDRMTransceiverInterface& trx, CSettings& Settings, QWidget* parent);

public slots:
    void accept() override;

protected:
    void keyPressEvent(QKeyEvent*) override;

private slots:
    void onCurrentItemChanged();
    void onItemChanged(QTreeWidgetItem* item, int column);
    void restoreDefault();
    void updateFilter();

private:
    void fill(bool bTransmitter);
    void addItem(QTreeWidgetItem* section, const QString& key, const QString& value, int option);
    void showValue(QTreeWidgetItem* item);

    CSettings& Settings;
    QMap<QPair<QString, QString>, QString> edits;
    QTreeWidget* pTree;
    QLineEdit* pFilter;
    QCheckBox* pShowAll;
    QLabel* pHelp;
    QPushButton* pDefault;
    QPushButton* pSave;
};

#endif
