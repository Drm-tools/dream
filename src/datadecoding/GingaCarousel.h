// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "DABMOT.h"
#include <set>

struct GingaApplication
{
    int directory = -1;
    size_t received = 0, total = 0;
    std::string entry;
    std::map<std::string, std::string> files;
    bool html() const { return entry.size() > 5 && entry.compare(entry.size()-5, 5, ".html") == 0; }
    bool ready() const { return total && received == total && !entry.empty(); }
};

// Read only the transport IDs listed in the current MOT directory. Objects
// can arrive out of order or repeat. Copy payloads only at the user's request.
class CGingaCarousel final : public CMOTDABDec
{
public:
    explicit CGingaCarousel(uint32_t id, bool htmlEnabled = false)
        : CMOTDABDec(true), service(id), allowHtml(htmlEnabled) {}
    const uint32_t service;
    const bool allowHtml;

    // Use portable, relative names. Never normalize two different paths
    // into the same local filename.
    static bool validPath(const std::string& path)
    {
        if (path.empty() || path.size() > 1024 || path.find_first_of("\\:") != std::string::npos)
            return false;
        size_t start = 0;
        for (size_t i = 0; i <= path.size(); ++i) {
            if (i == path.size() || path[i] == '/') {
                if (start == i || path[i-1] == '.' || path[i-1] == ' ')
                    return false;
                start = i+1;
            } else if (static_cast<unsigned char>(path[i]) < 32)
                return false;
        }
        return true;
    }

    GingaApplication snapshot(bool includeFiles)
    {
        GingaApplication app;
        const auto& ids = MOTDirectory.vecObjects;
        const auto index = MOTDirectory.DirectoryIndex.find(1);
        if (MOTmode != directoryMode || index == MOTDirectory.DirectoryIndex.end() ||
            ids.empty() || ids.size() > 1024 || int(ids.size()) != MOTDirectory.iNumberOfObjects)
            return app;

        app.directory = MOTDirectory.TransportID;
        app.entry = index->second;
        const bool ncl = app.entry.size() > 4 && app.entry.compare(app.entry.size()-4, 4, ".ncl") == 0;
        if (!validPath(app.entry) || !(ncl || (allowHtml && app.html())))
            return {};
        app.total = ids.size();
        std::set<std::string> names;
        size_t remaining = 32 * 1024 * 1024;
        for (auto id : ids) {
            auto it = MOTCarousel.find(id);
            if (it == MOTCarousel.end() || !it->second.bComplete)
                continue;
            auto& obj = it->second;
            auto& bytes = obj.Body.vecData;
            if (bytes.Size() <= 0 || size_t(bytes.Size()) > remaining ||
                !validPath(obj.strName) || !names.insert(obj.strName).second)
                return {};
            remaining -= bytes.Size();
            ++app.received;
        }
        if (app.ready()) {
            if (!names.count(app.entry))
                return {};
            if (includeFiles) {
                for (auto id : ids) {
                    auto& obj = MOTCarousel.at(id);
                    auto& bytes = obj.Body.vecData;
                    app.files.emplace(obj.strName, std::string(
                        reinterpret_cast<const char*>(&bytes[0]), bytes.Size()));
                }
            }
        }
        return app;
    }
};
