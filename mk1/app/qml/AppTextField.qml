import QtQuick
import QtQuick.Controls
import Crusader

TextField {
    id: field

    font.family: Theme.fontFamily
    color: Theme.foreground
    placeholderTextColor: "#777777"

    background: Rectangle {
        color: "#161616"
        border.color: field.activeFocus ? Theme.accent : "#333333"
        border.width: 1
        radius: 4
    }
}
