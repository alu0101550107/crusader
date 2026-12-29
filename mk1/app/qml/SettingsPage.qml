import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Crusader

Page {
    id: page

    readonly property real scaleFactor: Window.window?.scaleFactor ?? 1

    background: Rectangle {
        color: Theme.background
    }

    header: ToolBar {
        implicitHeight: 44 * Window.window.scaleFactor
        background: Rectangle {
            color: Theme.background
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 12

            Label {
                text: "AJUSTES:"
                font.family: Theme.fontFamily
                font.bold: true
                font.letterSpacing: 2
                font.pixelSize: 16 * Window.window.scaleFactor
                color: Theme.foreground
                Layout.fillWidth: true
            }

            ToolButton {
                visible: (page.StackView.view?.depth ?? 0) > 1
                implicitWidth: 36 * Window.window.scaleFactor
                implicitHeight: implicitWidth
                background: Item {}
                contentItem: Text {
                    text: "<"
                    color: Theme.foreground
                    opacity: 0.7
                    font.pixelSize: 18 * Window.window.scaleFactor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: page.Window.window.goBack()
            }
        }
    }

    // Instancia unica compartida por las tres filas -- editingProperty dice
    // a onAccepted en cual de las tres propiedades de Theme escribir.
    ColorPickerDialog {
        id: colorPicker
        property string editingProperty: ""
        onAccepted: {
            if (editingProperty === "background")
                Theme.background = pickedColor;
            else if (editingProperty === "foreground")
                Theme.foreground = pickedColor;
            else if (editingProperty === "accent")
                Theme.accent = pickedColor;
        }
    }

    // Se pide la contraseña maestra antes de activar la huella porque
    // BiometricBridge.enable() necesita cifrarla con la clave del
    // Keystore -- ver BiometricHelper.java.
    Dialog {
        id: biometricPasswordDialog
        modal: true
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - 40 : 300, 300)

        background: Rectangle {
            color: Theme.background
            border.color: Theme.accent
            border.width: 1
            radius: 4
        }

        header: Label {
            text: "Confirma tu contraseña maestra"
            color: Theme.accent
            font.bold: true
            font.family: Theme.fontFamily
            wrapMode: Text.WordWrap
            padding: 12
        }

        contentItem: TextField {
            id: biometricPasswordField
            placeholderText: "Contraseña maestra"
            echoMode: TextInput.Password
            font.family: Theme.fontFamily
            color: Theme.foreground
            background: Rectangle {
                color: "#161616"
                border.color: biometricPasswordField.activeFocus ? Theme.accent : "#333333"
                border.width: 1
                radius: 4
            }
        }

        footer: RowLayout {
            width: biometricPasswordDialog.width
            spacing: 8

            Button {
                text: "Cancelar"
                Layout.fillWidth: true
                Layout.margins: 8
                onClicked: biometricPasswordDialog.reject()
            }
            Button {
                text: "Confirmar"
                Layout.fillWidth: true
                Layout.margins: 8
                onClicked: biometricPasswordDialog.accept()
            }
        }

        onAccepted: {
            // Sin comprobarla aqui, se guardaria una contraseña que luego no
            // abre la boveda.
            if (vault.isMasterPassword(biometricPasswordField.text))
                biometric.enable(biometricPasswordField.text);
            else
                biometricErrorLabel.text = "Contraseña maestra incorrecta";
            biometricPasswordField.text = "";
        }
        onRejected: biometricPasswordField.text = ""
        onOpened: {
            biometricErrorLabel.text = "";
            biometricPasswordField.forceActiveFocus();
        }
    }

    Connections {
        target: biometric
        function onEnableFinished(success, errorMessage) {
            if (!success)
                biometricErrorLabel.text = errorMessage;
        }
    }

    AppDialog {
        id: passwordDialog

        property string errorText: ""

        title: "Cambiar contraseña maestra"
        confirmText: changeTimer.running ? "Cambiando..." : "Cambiar"
        confirmEnabled: currentField.text.length > 0 && newField.text.length > 0 && repeatField.text.length > 0 && !changeTimer.running
        closePolicy: changeTimer.running ? Popup.NoAutoClose : Popup.CloseOnEscape
        onOpened: {
            passwordChangedLabel.visible = false;
            errorText = "";
            currentField.forceActiveFocus();
        }
        onClosed: {
            currentField.text = "";
            newField.text = "";
            repeatField.text = "";
            showPasswords.checked = false;
        }

        contentItem: Column {
            spacing: 10

            Label {
                width: parent.width
                text: "Mejor larga: cuatro o más palabras al azar se recuerdan bien y son difíciles de adivinar. Si la olvidas, no se puede recuperar."
                color: Theme.foreground
                font.family: Theme.fontFamily
                font.pixelSize: 12 * page.scaleFactor
                wrapMode: Text.WordWrap
            }
            AppTextField {
                id: currentField
                width: parent.width
                placeholderText: "Contraseña actual"
                echoMode: showPasswords.checked ? TextInput.Normal : TextInput.Password
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                onTextEdited: passwordDialog.errorText = ""
                onAccepted: newField.forceActiveFocus()
            }
            AppTextField {
                id: newField
                width: parent.width
                placeholderText: "Contraseña nueva (mínimo 8)"
                echoMode: currentField.echoMode
                inputMethodHints: currentField.inputMethodHints
                onTextEdited: passwordDialog.errorText = ""
                onAccepted: repeatField.forceActiveFocus()
            }
            AppTextField {
                id: repeatField
                width: parent.width
                placeholderText: "Repetir la nueva"
                echoMode: currentField.echoMode
                inputMethodHints: currentField.inputMethodHints
                onTextEdited: passwordDialog.errorText = ""
                onAccepted: if (passwordDialog.confirmEnabled)
                    passwordDialog.confirmed()
            }
            RowLayout {
                width: parent.width

                Label {
                    text: "Mostrar contraseñas"
                    color: Theme.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: 12 * page.scaleFactor
                    Layout.fillWidth: true
                }
                Switch {
                    id: showPasswords
                }
            }
            Label {
                width: parent.width
                visible: text.length > 0
                text: passwordDialog.errorText
                color: "#ff5555"
                font.family: Theme.fontFamily
                font.pixelSize: 12 * page.scaleFactor
                wrapMode: Text.WordWrap
            }
        }

        closeOnConfirm: false
        onConfirmed: {
            if (newField.text !== repeatField.text)
                errorText = "Las contraseñas nuevas no coinciden.";
            else
                changeTimer.start();
        }

        // Deja pintar "Cambiando...": changeMasterPassword() bloquea.
        Timer {
            id: changeTimer
            interval: 50
            onTriggered: {
                // Al cambiarla, Main.qml desactiva la huella: guarda la antigua.
                var hadBiometric = biometric.enabled;
                var replacement = newField.text;
                passwordDialog.errorText = vault.changeMasterPassword(currentField.text, replacement);
                if (passwordDialog.errorText.length > 0)
                    return;
                passwordDialog.close();
                passwordChangedLabel.visible = true;
                biometricErrorLabel.text = "";
                if (hadBiometric)
                    biometric.enable(replacement);
            }
        }
    }

    component ColorRow: RowLayout {
        property string label: ""
        property color swatchColor: "white"
        property string propertyName: ""
        Layout.fillWidth: true

        Label {
            text: label
            color: Theme.foreground
            font.family: Theme.fontFamily
            font.pixelSize: 13 * Window.window.scaleFactor
            Layout.fillWidth: true
        }

        Rectangle {
            width: 40 * Window.window.scaleFactor
            height: 28 * Window.window.scaleFactor
            radius: 4
            color: swatchColor
            border.color: "#444444"
            border.width: 1

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    colorPicker.editingProperty = propertyName;
                    colorPicker.pickedColor = swatchColor;
                    colorPicker.open();
                }
            }
        }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        // Por defecto seria contentWidth, que a su vez depende del ancho.
        implicitWidth: 340

        ColumnLayout {
            x: (scroll.availableWidth - width) / 2
            width: Math.min(scroll.availableWidth * 0.85, 340)
            spacing: 20 * Window.window.scaleFactor

            AppButton {
                text: sync.linked ? "SINCRONIZACIÓN: " + sync.account : "SINCRONIZAR DISPOSITIVOS"
                Layout.fillWidth: true
                Layout.topMargin: 24 * page.scaleFactor
                onClicked: page.Window.window.showSync()
            }

            Label {
                text: "COLORES"
                color: Theme.accent
                font.family: Theme.fontFamily
                font.bold: true
                font.pixelSize: 12 * Window.window.scaleFactor
            }

            ColorRow {
                label: "Fondo"
                swatchColor: Theme.background
                propertyName: "background"
            }
            ColorRow {
                label: "Texto"
                swatchColor: Theme.foreground
                propertyName: "foreground"
            }
            ColorRow {
                label: "Acento"
                swatchColor: Theme.accent
                propertyName: "accent"
            }

            Button {
                id: resetButton
                text: "RESTAURAR VALORES POR DEFECTO"
                Layout.fillWidth: true
                Layout.topMargin: 12 * Window.window.scaleFactor
                onClicked: Theme.resetToDefaults()

                contentItem: Text {
                    text: resetButton.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 11 * Window.window.scaleFactor
                    color: Theme.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    color: resetButton.pressed ? "#1c1c1c" : "transparent"
                    border.color: "#444444"
                    border.width: 1
                    radius: 4
                }
            }

            Label {
                text: "SEGURIDAD"
                color: Theme.accent
                font.family: Theme.fontFamily
                font.bold: true
                font.pixelSize: 12 * Window.window.scaleFactor
                Layout.topMargin: 8 * Window.window.scaleFactor
            }

            AppButton {
                text: "CAMBIAR CONTRASEÑA MAESTRA"
                Layout.fillWidth: true
                onClicked: passwordDialog.open()
            }

            Label {
                id: passwordChangedLabel
                visible: false
                text: "Contraseña maestra cambiada." + (sync.linked ? " Tus otros dispositivos te pedirán la nueva al sincronizar. En Sincronización puedes borrar del servidor las versiones que aún se abren con la antigua." : "")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                color: Theme.accent
                font.family: Theme.fontFamily
                font.pixelSize: 12 * page.scaleFactor
            }

            // Oculto si no hay hardware/huellas registradas, y siempre en
            // escritorio (ver BiometricBridge.cpp).
            RowLayout {
                visible: biometric.available
                Layout.fillWidth: true

                Label {
                    text: "Desbloqueo con huella"
                    color: Theme.foreground
                    font.family: Theme.fontFamily
                    font.pixelSize: 13 * Window.window.scaleFactor
                    Layout.fillWidth: true
                }

                Switch {
                    id: biometricSwitch
                    checked: biometric.enabled
                    onClicked: {
                        // El clic ya cambio "checked" localmente y rompio el
                        // binding -- se restaura de inmediato para que el
                        // interruptor siempre refleje biometric.enabled de
                        // verdad, y la accion de activar/desactivar depende
                        // del estado anterior, no del visual a medio cambiar.
                        var wasEnabled = biometric.enabled;
                        checked = Qt.binding(function () {
                            return biometric.enabled;
                        });
                        if (wasEnabled)
                            biometric.disable();
                        else
                            biometricPasswordDialog.open();
                    }
                }
            }

            Label {
                id: biometricErrorLabel
                visible: text.length > 0
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                Layout.bottomMargin: 24 * page.scaleFactor
                color: "#ff5555"
                font.family: Theme.fontFamily
                font.pixelSize: 12 * Window.window.scaleFactor
            }
        }
    }
}
