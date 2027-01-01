/******************************************************************************\
 * British Broadcasting Corporation
 * Copyright (c) 2009, 2012
 *
 * Author(s):
 *         Julian Cable, David Flamand (rewrite)
 *
 * Description: MOT Broadcast Website Viewer
 *
 *
 ******************************************************************************
 *
 * This program is free software; you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation; either version 2 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
\******************************************************************************/

#ifndef _BWSVIEWERWEBENGINE_H
#define _BWSVIEWERWEGENGINE_H

#include "ui_BWSViewerWebEngineWidgets.h"
#include "DialogUtil.h"
#include "CWindow.h"
#include "../util/Utilities.h"
#include <QMutex>
#include <QWebEngineUrlSchemeHandler>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineUrlRequestJob>
#include <atomic>
#include <map>
#include <string>


class CMOTObject;
class CRx;
class CDataDecoder;
class QWebEngineProfile;


class CWebsiteObject
{
public:
    CWebsiteObject(unsigned int id, const QString& strContentType, CVector<_BYTE>& vecbData)
        : id(id), strContentType(strContentType),
        data(QByteArray((const char*)&vecbData[0], vecbData.Size())) {}
    virtual ~CWebsiteObject() {}
    unsigned int    id;
    QString         strContentType;
    QByteArray      data;
};


class CWebsiteCache : public QObject
{
    Q_OBJECT

public:
    CWebsiteCache() : id_counter(0), total_size(0) {}
    virtual ~CWebsiteCache() {}
    void GetObjectCountAndSize(unsigned int& count, unsigned int& size);
    void ClearAll();
    void AddObject(QString strObjName, QString strContentType, CVector<_BYTE>& vecbData);
    bool GetObject(const QString& strObjName, QString& strContentType, QByteArray& data);
    bool SetDirectoryIndex(const QString strNewDirectoryIndex);
    QString GetDirectoryIndex();

protected:
    CWebsiteObject* FindObject(const QString& strObjName);
    std::map<QString,CWebsiteObject> objects;
    QMutex          mutex;
    QString         strDirectoryIndex;
    unsigned int    id_counter;
    unsigned int    total_size;

signals:
        void ObjectAdded(QString strObjName);
};


/* Answers the requests of the web view with the objects received by radio.
   A request for an object not received yet waits for it */
class CBWSSchemeHandler : public QWebEngineUrlSchemeHandler
{
    Q_OBJECT

public:
    CBWSSchemeHandler(CWebsiteCache& cache, CCounter& waitobjs, QObject* parent = nullptr);
    void requestStarted(QWebEngineUrlRequestJob* job) override;

protected:
    bool Reply(const QString& path, QWebEngineUrlRequestJob* job);
    CWebsiteCache&      cache;
    CCounter&           waitobjs;
    std::multimap<QString, QWebEngineUrlRequestJob*> waiting;

public slots:
    void OnObjectAdded(QString strObjName);
};


/* Keeps the web view off the network when external content is not allowed.
   Qt can call it from another thread */
class CBWSRequestInterceptor : public QWebEngineUrlRequestInterceptor
{
public:
    CBWSRequestInterceptor(QObject* parent = nullptr)
        : QWebEngineUrlRequestInterceptor(parent), bAllowExternalContent(false) {}
    void interceptRequest(QWebEngineUrlRequestInfo& info) override;
    std::atomic<bool>   bAllowExternalContent;
};


class BWSViewer : public CWindow, public Ui_BWSViewer
{
    Q_OBJECT

public:
    BWSViewer(CRx&, CSettings&, QWidget* parent = 0);
    virtual ~BWSViewer();
    /* Must be called before the QApplication is created */
    static void RegisterUrlScheme();

protected:
    QTimer          Timer;
    CRx&            rx;
    CDataDecoder*   decoder;
    CWebsiteCache   cache;
    bool            bHomeSet;
    bool            bPageLoading;
    bool            bSaveFileToDisk;
    bool            bRestrictedProfile;
    bool            bAllowExternalContent;
    bool            bClearCacheOnNewService;
    bool            bDirectoryIndexChanged;
    unsigned int    iLastAwaitingOjects;
    CCounter        waitobjs;
    QWebEngineProfile*      profile;
    CBWSRequestInterceptor* interceptor;
    uint32_t        iLastServiceID;
    uint32_t        iCurrentDataServiceID;
    bool            bLastServiceValid;
    uint32_t        iLastValidServiceID;
    QString         strLastLabel;

    bool Changed();
    void SaveMOTObject(const QString& strObjName, const CMOTObject& obj);
    bool RemoveDir(const QString &dirName, int level = 0);
    void SetupSavePath(QString& strSavePath);
    void UpdateButtons();
    void UpdateStatus();
    void UpdateWindowTitle(const uint32_t iServiceID, const bool bServiceValid, QString strLabel);
    QString ObjectStr(unsigned int count);
    void GetServiceParams(uint32_t* iServiceID=nullptr, bool* bServiceValid=nullptr, QString* strLabel=nullptr, ETypeRxStatus* eStatus=nullptr);
    virtual void eventShow(QShowEvent*);
    virtual void eventHide(QHideEvent*);

public slots:
    void OnTimer();
    void OnClearCache();
    void OnHome();
    void OnStopRefresh();
    void OnBack();
    void OnForward();
    void OnSetProfile(bool);
    void OnSaveFileToDisk(bool);
    void OnAllowExternalContent(bool);
    void OnClearCacheOnNewService(bool);
    void OnWebViewLoadStarted();
    void OnWebViewLoadFinished(bool ok);
    void OnWebViewTitleChanged(const QString& title);
    void Update();
};

#endif