import QtQuick
import QtQuick.Controls.Basic

Flickable {
    clip: true
    flickableDirection: Flickable.VerticalFlick
    boundsBehavior: Flickable.StopAtBounds
    maximumFlickVelocity: 2300
    flickDeceleration: 3100
    ScrollBar.vertical: PanelScrollBar {}
}
