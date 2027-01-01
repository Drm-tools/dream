// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDialog>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

class CRx;
class QLabel;
class QPushButton;
struct GingaApplication;

class GingaViewer : public QDialog
{
public:
    GingaViewer(CRx&, QWidget*);
    ~GingaViewer() override;

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void refresh();
    void launch();
    void stop();
    GingaApplication application(bool withFiles, quint32& service);

    CRx& rx;
    QTimer timer;
    QLabel *progress, *status;
    QPushButton *open, *stopButton, *choose;
    QString nclPlayer, htmlPlayer;
    bool html = false;
    QString& player() { return html ? htmlPlayer : nclPlayer; }
    quint32 displayedService = 0;
    int displayedDirectory = -1;
    std::unique_ptr<QTemporaryDir> workspace;
    QProcess process;
};
