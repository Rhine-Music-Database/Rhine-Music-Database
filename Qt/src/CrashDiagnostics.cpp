#include "CrashDiagnostics.h"

#include <QCoreApplication>
#include <QQuickWindow>
#include <rhi/qrhi.h>

CrashDiagnostics::CrashDiagnostics() = default;

CrashDiagnostics::~CrashDiagnostics() = default;

bool CrashDiagnostics::start(QCoreApplication &application) {
    Q_UNUSED(application);
    return false;
}

void CrashDiagnostics::stop() {}

void CrashDiagnostics::stopInternal(bool clearData) {
    Q_UNUSED(clearData);
}

bool CrashDiagnostics::supported() {
    return false;
}

void CrashDiagnostics::clearHistory() {}

void CrashDiagnostics::setGraphicsBackend(const QString &backend) {
    Q_UNUSED(backend);
}

void CrashDiagnostics::setRenderContext(QRhi *rhi, QSize render, QSize display, const QString &mode) {
    Q_UNUSED(rhi);
    Q_UNUSED(render);
    Q_UNUSED(display);
    Q_UNUSED(mode);
}

void CrashDiagnostics::recordResource(QRhiResource *resource) {
    Q_UNUSED(resource);
}

void CrashDiagnostics::attach(QQuickWindow *window) {
    Q_UNUSED(window);
}

CrashRenderScope::CrashRenderScope(const char *stage, std::source_location source) {
    Q_UNUSED(stage);
    Q_UNUSED(source);
}

CrashRenderScope::~CrashRenderScope() = default;
