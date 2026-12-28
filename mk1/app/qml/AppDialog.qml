import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Crusader

// Dialogo de confirmacion. El contenido va dentro, como en cualquier Dialog.
Dialog {
    id: dialog

    property string confirmText: "Aceptar"
    property color accentColor: Theme.accent
    property bool confirmEnabled: true
    // Si es false, confirmar solo emite confirmed() y el dialogo sigue abierto.
    property bool closeOnConfirm: true

    signal confirmed

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 40 : 320, 320)

    background: Rectangle {
        color: Theme.background
        border.color: dialog.accentColor
        border.width: 1
        radius: 4
    }

    header: Label {
        text: dialog.title
        color: dialog.accentColor
        font.bold: true
        font.family: Theme.fontFamily
        wrapMode: Text.WordWrap
        padding: 12
    }

    footer: RowLayout {
        spacing: 0

        AppButton {
            text: "Cancelar"
            accentColor: Theme.foreground
            Layout.fillWidth: true
            Layout.margins: 8
            onClicked: dialog.reject()
        }
        AppButton {
            text: dialog.confirmText
            primary: true
            accentColor: dialog.accentColor
            enabled: dialog.confirmEnabled
            Layout.fillWidth: true
            Layout.margins: 8
            onClicked: {
                dialog.confirmed();
                if (dialog.closeOnConfirm)
                    dialog.accept();
            }
        }
    }
}
