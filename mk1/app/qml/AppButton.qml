import QtQuick
import QtQuick.Controls
import QtQuick.Window
import Crusader

// Solido si es la accion principal (primary); si no, solo el borde.
Button {
    id: button

    property bool primary: false
    property color accentColor: Theme.accent

    padding: 10
    opacity: enabled ? 1 : 0.4

    contentItem: Text {
        text: button.text
        font.family: Theme.fontFamily
        font.pixelSize: (button.primary ? 13 : 12) * (Window.window?.scaleFactor ?? 1)
        font.bold: button.primary
        color: button.primary ? Theme.background : button.accentColor
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: 4
        color: button.primary ? (button.pressed ? Qt.darker(button.accentColor, 1.2) : button.accentColor) : (button.pressed ? "#1c1c1c" : "transparent")
        border.color: button.accentColor
        border.width: 1
    }
}
