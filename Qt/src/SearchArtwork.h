#pragma once
#include <QImage>
#include <QStringList>

namespace SearchArtwork {
QStringList keys(const QStringList &categories);
QImage render(int index);
QImage charts(bool glass, bool dark);
}
