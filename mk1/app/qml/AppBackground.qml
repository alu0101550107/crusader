import QtQuick
import Crusader

// Fondo con el casco: en el movil llena la pantalla y en escritorio se ve entero.
Rectangle {
    id: background

    property bool blurred: true
    readonly property string suffix: blurred ? "_blurred.png" : ".png"

    color: Theme.background
    clip: true

    Image {
        anchors.fill: parent
        anchors.margins: mobileUi ? 0 : parent.height * 0.12
        // helmet es la misma imagen con fondo transparente.
        source: (mobileUi ? "assets/crusader_phone_background" : "assets/helmet") + background.suffix
        fillMode: mobileUi ? Image.PreserveAspectCrop : Image.PreserveAspectFit
        opacity: 0.28                         // clave: bajo, si no, tapa el texto
    }
}
