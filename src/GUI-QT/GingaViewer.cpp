// SPDX-License-Identifier: GPL-2.0-or-later
#include "GingaViewer.h"
#include "../main-Qt/crx.h"
#include "../datadecoding/DataDecoder.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace {
// Only materialize an explicitly requested snapshot in a fresh private directory.
// Do not rewrite names, since NCL references and relative Lua paths must agree.
QString stageApplication(const GingaApplication& app, const QDir& root)
{
    if (!app.ready() || app.files.size() != app.total || !app.files.count(app.entry))
        return {};
    QString entry;
    for (const auto& file : app.files) {
        const QString name = QString::fromStdString(file.first);
        if (!CGingaCarousel::validPath(file.first) || name.toUtf8().toStdString() != file.first)
            return {};
        const QString path = root.filePath(name);
        if (file.first == app.entry)
            entry = path;
        QFile out(path);
        if (!root.mkpath(QFileInfo(path).absolutePath()) ||
            !out.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            out.write(file.second.data(), file.second.size()) != qint64(file.second.size()) ||
            !out.flush())
            return {};
    }
    return entry;
}
}

GingaViewer::GingaViewer(CRx& receiver, QWidget* parent)
    : QDialog(parent), rx(receiver), player(QStandardPaths::findExecutable("ginga"))
{
    setWindowTitle(tr("Ginga (NCL)"));
    auto* layout = new QVBoxLayout(this);
    progress = new QLabel(this);
    progress->setTextFormat(Qt::PlainText);
    layout->addWidget(progress);
    auto* warning = new QLabel(tr("Only open applications from broadcasters you trust. "
                                 "Ginga can run Lua scripts with your account’s permissions."), this);
    warning->setWordWrap(true);
    layout->addWidget(warning);
    status = new QLabel(this);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    auto* buttons = new QHBoxLayout;
    open = new QPushButton(tr("Open in Ginga"), this);
    open->setAutoDefault(false);
    stopButton = new QPushButton(tr("Stop"), this);
    auto* choose = new QPushButton(tr("Choose player…"), this);
    buttons->addWidget(choose);
    buttons->addStretch();
    buttons->addWidget(stopButton);
    buttons->addWidget(open);
    layout->addLayout(buttons);
    if (player.isEmpty())
        status->setText(tr("Ginga was not found. Choose the Ginga executable."));
    connect(choose, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Choose Ginga executable"), player);
        if (!path.isEmpty()) {
            player = path;
            status->setText(path);
            refresh();
        }
    });
    connect(open, &QPushButton::clicked, this, &GingaViewer::launch);
    connect(stopButton, &QPushButton::clicked, this, &GingaViewer::stop);
    connect(&timer, &QTimer::timeout, this, &GingaViewer::refresh);
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    connect(&process, &QProcess::started, this, [this] {
        status->setText(tr("Ginga is running."));
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        status->setText(process.errorString());
        if (process.state() == QProcess::NotRunning)
            workspace.reset();
    });
    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int code, QProcess::ExitStatus exit) {
        workspace.reset();
        status->setText(exit == QProcess::NormalExit && !code ? tr("Ginga closed.")
                                                             : tr("Ginga exited with an error."));
    });
}

GingaViewer::~GingaViewer()
{
    stop();
}

void GingaViewer::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    refresh();
    timer.start(500);
}

void GingaViewer::hideEvent(QHideEvent* event)
{
    timer.stop();
    stop();
    QDialog::hideEvent(event);
}

void GingaViewer::stop()
{
    if (process.state() != QProcess::NotRunning) {
        process.terminate();
        if (!process.waitForFinished(500)) {
            process.kill();
            process.waitForFinished(500);
        }
        status->setText(tr("Ginga stopped."));
    }
}

GingaApplication GingaViewer::application(bool withFiles, quint32& service)
{
    auto& params = *rx.GetParameters();
    params.Lock();
    const auto& selected = params.Service[params.GetCurSelDataService()];
    service = selected.iServiceID;
    const bool valid = CDataDecoder::IsGinga(selected.DataParam);
    params.Unlock();
    auto* decoder = rx.GetDataDecoder();
    return valid && decoder ? decoder->GetGingaApplication(service, withFiles) : GingaApplication{};
}

void GingaViewer::refresh()
{
    quint32 service;
    const auto app = application(false, service);
    if (service != displayedService || (app.directory < 0 && displayedDirectory >= 0))
        stop();
    displayedService = service;
    displayedDirectory = app.directory;
    progress->setText(app.total ? tr("%1 — %2 of %3 files received")
                      .arg(QString::fromStdString(app.entry)).arg(app.received).arg(app.total)
                                : tr("Waiting for the Ginga directory…"));
    const bool idle = process.state() == QProcess::NotRunning;
    open->setEnabled(idle && !player.isEmpty() && app.ready());
    stopButton->setEnabled(!idle);
}

void GingaViewer::launch()
{
    quint32 service;
    const auto app = application(true, service);
    if (!app.ready() || service != displayedService || app.directory != displayedDirectory ||
        process.state() != QProcess::NotRunning) {
        refresh();
        return;
    }
    workspace = std::make_unique<QTemporaryDir>();
    const auto entry = workspace->isValid() ? stageApplication(app, QDir(workspace->path())) : QString();
    if (entry.isEmpty()) {
        workspace.reset();
        status->setText(tr("Could not safely save this application."));
        return;
    }
    status->setText(tr("Opening %1").arg(QString::fromStdString(app.entry)));
    process.setWorkingDirectory(QFileInfo(entry).absolutePath());
    process.start(player, QStringList{entry});
    refresh();
}
