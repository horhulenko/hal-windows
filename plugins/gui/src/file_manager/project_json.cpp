#include "gui/file_manager/project_json.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonObject>

namespace hal {
    ProjectJson::ProjectJson(const QString& filename)
        : mStatus(NotExisting)
    {
        mPathname = QFileInfo(filename).path();

        QFile ff(filename);
        if (!ff.exists()) return;

        mStatus = CannotOpen;
        if (!ff.open(QIODevice::ReadOnly)) return;

        mStatus = ParseError;
        mDocument = QJsonDocument::fromJson(ff.readAll(), &mParseError);
        if (mParseError.error != QJsonParseError::NoError) return;
        if (!mDocument.isObject()) return;

        // Both names are read before either file is checked: the caller needs the gate library (to load the plugin that
        // parses it) also when the netlist entry is stale.
        const QJsonObject json = mDocument.object();
        mNetlist = json["netlist"].toString();
        mGatelib = json["gate_library"].toString();

        // A named file that does not exist is looked for by its name in the project directory. This covers a project
        // that was moved (absolute paths) and a netlist entry that still points into the autosave directory.
        const auto resolve = [this](QString& name) {
            const QFileInfo named(QFileInfo(name).isAbsolute() ? name : QDir(mPathname).absoluteFilePath(name));
            if (named.exists())
                return true;
            const QString inProject = QFileInfo(name).fileName();
            if (QFileInfo(QDir(mPathname).absoluteFilePath(inProject)).exists())
            {
                name = inProject;
                return true;
            }
            return false;
        };

        mStatus = NetlistError;
        if (mNetlist.isEmpty() || !resolve(mNetlist)) return;

        mStatus = GatelibError;
        if (mGatelib.isEmpty() || !resolve(mGatelib)) return;

        mStatus = Ok;
    }

    void ProjectJson::setGateLibraryFilename(const QString& gl)
    {
        if (mGatelib == gl) return;
        mGatelib = gl;

        QJsonObject obj = mDocument.object();
        obj.remove("gate_library");
        obj.insert("gate_library", mGatelib);
        mDocument = QJsonDocument(obj);

        QString fname = QDir(mPathname).absoluteFilePath(".project.json");
        QFile::remove(fname);
        QFile of(fname);
        if (of.open(QIODevice::WriteOnly))
            of.write(mDocument.toJson(QJsonDocument::Compact));
    }
}
