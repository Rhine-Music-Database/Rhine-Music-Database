#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaMethod>
#include <QtTest/QTest>
#include <cstdio>

// 发现阶段仅读取静态元对象，不创建窗口、存储目录或音频设备。
#define RHINE_TEST(name, title) Q_CLASSINFO(#name, title) Q_SLOT void name()

inline int listQtTests(const QMetaObject &meta) {
    QJsonArray cases;
    for (int i = meta.methodOffset(); i < meta.methodCount(); ++i) {
        const auto method = meta.method(i);
        if (method.methodType() != QMetaMethod::Slot || method.access() != QMetaMethod::Private) {
            continue;
        }
        const auto name = method.name();
        if (name == "init" || name == "cleanup" || name == "initTestCase" || name == "cleanupTestCase" ||
            name.endsWith("_data")) {
            continue;
        }
        const int index = meta.indexOfClassInfo(name.constData());
        if (index < 0 || method.parameterCount() || method.returnType() != QMetaType::Void) {
            std::fprintf(stderr, "Invalid Qt Test slot: %s\n", name.constData());
            return 2;
        }
        cases.append(QJsonObject{{"name", QString::fromLatin1(name)},
                                 {"title", QString::fromUtf8(meta.classInfo(index).value())}});
    }
    const auto bytes = QJsonDocument(cases).toJson(QJsonDocument::Compact);
    return !cases.isEmpty() && std::fwrite(bytes.constData(), 1, bytes.size(), stdout) == size_t(bytes.size())
               ? 0
               : 2;
}
