// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <exception>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QInputDialog>
#include <QMessageBox>
#include <QProgressDialog>
#include <QtConcurrent/QtConcurrentRun>
#include <fmt/format.h>
#include "citra_qt/mod_installer.h"
#include "citra_qt/mod_installer_core.h"
#include "common/file_util.h"
#include "common/settings.h"

namespace ModInstaller {
namespace {

QString Tr(const char* text) {
    return QCoreApplication::translate("ModInstaller", text);
}

std::filesystem::path ToPath(const QString& path) {
    return std::filesystem::path(path.toStdU16String());
}

} // namespace

void RunDialog(QWidget* parent, u64 program_id) {
    const QString title = Tr("Install Mod or Texture Pack");
    const QString folder = QFileDialog::getExistingDirectory(
        parent, Tr("Select the extracted mod or texture pack folder"));
    if (folder.isEmpty())
        return;

    try {
        const auto source = ToPath(QDir::cleanPath(folder));
        const auto candidates = Scan(source);
        if (candidates.empty()) {
            QMessageBox::warning(parent, title,
                                 Tr("No mod or texture pack found. Extract the archive first."));
            return;
        }

        std::size_t index = 0;
        if (candidates.size() > 1) {
            QStringList items;
            for (std::size_t i = 0; i < candidates.size(); ++i) {
                const auto relative = candidates[i].root.lexically_relative(source);
                items << QStringLiteral("%1: %2 (%3)")
                             .arg(i + 1)
                             .arg(QString::fromStdU16String(relative.generic_u16string()),
                                  candidates[i].kind == Kind::Mod ? Tr("Mod") : Tr("Textures"));
            }
            bool ok = false;
            const QString choice = QInputDialog::getItem(
                parent, title, Tr("Several variants found. Pick the one matching your game:"),
                items, 0, false, &ok);
            if (!ok)
                return;
            index = static_cast<std::size_t>(items.indexOf(choice));
        }
        const Candidate candidate = candidates.at(index);

        if (HasForeignTitleId(source, candidate.root, program_id) &&
            QMessageBox::question(parent, title,
                                  Tr("This download is labelled for a different title ID "
                                     "(possibly another region). Install anyway?")) !=
                QMessageBox::Yes) {
            return;
        }

        const bool textures = candidate.kind == Kind::Textures;
        const auto target = ToPath(QString::fromStdString(
            fmt::format("{}{}/{:016X}", FileUtil::GetUserPath(FileUtil::UserPath::LoadDir),
                        textures ? "textures" : "mods", program_id)));

        // Texture packs are several GB, so copy off the UI thread.
        QProgressDialog progress(Tr("Installing..."), QString(), 0, 0, parent);
        progress.setWindowModality(Qt::ApplicationModal);
        progress.setWindowFlag(Qt::WindowCloseButtonHint, false);
        progress.setMinimumDuration(0);
        progress.show();

        QString error;
        QEventLoop loop;
        QFutureWatcher<void> watcher;
        QObject::connect(&watcher, &QFutureWatcher<void>::finished, &loop, &QEventLoop::quit);
        watcher.setFuture(QtConcurrent::run([&] {
            try {
                Install(candidate, target);
            } catch (const std::exception& e) {
                error = QString::fromLocal8Bit(e.what());
            }
        }));
        loop.exec(QEventLoop::ExcludeUserInputEvents);
        progress.hide();

        if (!error.isEmpty()) {
            QMessageBox::critical(parent, title,
                                  Tr("Installation failed:") + QLatin1Char('\n') + error);
            return;
        }
        if (textures) {
            Settings::values.custom_textures.SetValue(true);
        }
        QMessageBox::information(parent, title,
                                 Tr("Installed. Replaced files were kept in a backup folder. "
                                    "Restart the game to apply."));
    } catch (const std::exception& e) {
        QMessageBox::critical(parent, title, QString::fromLocal8Bit(e.what()));
    }
}

} // namespace ModInstaller
