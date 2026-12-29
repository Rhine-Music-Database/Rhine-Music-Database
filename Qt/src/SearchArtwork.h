#pragma once
#include <QImage>
#include <QStringList>

namespace SearchArtwork {
QStringList keys(const QStringList &categories);
QImage render(int index);
}
