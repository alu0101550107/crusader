import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Crusader

Page {
    id: page

    readonly property real scaleFactor: Window.window?.scaleFactor ?? 1
    property string errorText: ""
    property string invitation: ""
    property bool oldVersionsDeleted: false

    // Sin boveda abierta (al estrenar la app) no hay dispositivos que gestionar.
    readonly property bool canManage: sync.linked && vault.isUnlocked

    Component.onCompleted: if (canManage)
        sync.refreshDevices()

    background: Rectangle {
        color: Theme.background
    }

    header: ToolBar {
        implicitHeight: 44 * page.scaleFactor
        background: Rectangle {
            color: Theme.background
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16

            Label {
                text: "SINCRONIZACIÓN:"
                font.family: Theme.fontFamily
                font.bold: true
                font.letterSpacing: 2
                font.pixelSize: 16 * page.scaleFactor
                color: Theme.foreground
                Layout.fillWidth: true
            }

            ToolButton {
                visible: (page.StackView.view?.depth ?? 0) > 1
                implicitWidth: 36 * page.scaleFactor
                implicitHeight: implicitWidth
                background: Item {}
                contentItem: Text {
                    text: "<"
                    color: Theme.foreground
                    opacity: 0.7
                    font.pixelSize: 18 * page.scaleFactor
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: page.Window.window.goBack()
            }
        }
    }

    Connections {
        target: sync
        function onRequestFailed(message) {
            page.errorText = message;
        }
        function onInvitationReady(invitation) {
            page.invitation = invitation;
        }
        function onOldVersionsDeleted() {
            page.errorText = "";
            page.oldVersionsDeleted = true;
        }
        function onLinkedChanged() {
            page.errorText = "";
            page.invitation = "";
            invitationField.text = "";
            if (page.canManage)
                sync.refreshDevices();
        }
        function onDevicesChanged() {
            page.errorText = "";
        }
    }

    AppDialog {
        id: unlinkDialog
        title: "¿Desconectar este dispositivo?"
        confirmText: "Desconectar"
        accentColor: "#ff5555"
        onAccepted: sync.unlink()

        contentItem: BodyText {
            text: "Dejará de sincronizarse. Tus cuentas seguirán guardadas aquí, y para volver a conectarlo hará falta otra invitación."
        }
    }

    AppDialog {
        id: deleteOldDialog
        title: "¿Borrar las versiones anteriores?"
        confirmText: "Borrar"
        accentColor: "#ff5555"
        onAccepted: {
            page.errorText = "";
            page.oldVersionsDeleted = false;
            sync.deleteOldVersions();
        }

        contentItem: BodyText {
            text: "El servidor guarda las últimas 50 versiones de tu bóveda por si hay que recuperar algo. Las anteriores a un cambio de contraseña maestra se siguen abriendo con la antigua. Se quedará solo la actual, y no se puede deshacer."
        }
    }

    AppDialog {
        id: revokeDialog
        property string deviceId: ""
        property string deviceName: ""
        title: "¿Quitar " + deviceName + "?"
        confirmText: "Quitar"
        accentColor: "#ff5555"
        onAccepted: sync.revokeDevice(deviceId)

        contentItem: BodyText {
            text: "Dejará de sincronizarse, pero conservará las cuentas que ya tenga guardadas."
        }
    }

    // Para copiar la invitacion (ver EntryDetailPage.qml).
    TextEdit {
        id: clipboardHelper
        visible: false
    }

    component SectionTitle: Label {
        color: Theme.accent
        font.family: Theme.fontFamily
        font.bold: true
        font.pixelSize: 12 * page.scaleFactor
        Layout.topMargin: 8 * page.scaleFactor
    }

    component BodyText: Label {
        color: Theme.foreground
        font.family: Theme.fontFamily
        font.pixelSize: 12 * page.scaleFactor
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            x: (scroll.availableWidth - width) / 2
            width: Math.min(scroll.availableWidth * 0.85, 420)
            spacing: 12 * page.scaleFactor

            // --- Sin conectar ---

            ColumnLayout {
                visible: !sync.linked
                Layout.fillWidth: true
                Layout.topMargin: 16 * page.scaleFactor
                spacing: 12 * page.scaleFactor

                BodyText {
                    text: "Pega la invitación que te haya dado quien lleva el servidor, o la que genera otro dispositivo tuyo en esta misma pantalla."
                }

                AppTextField {
                    id: invitationField
                    placeholderText: "crusader://..."
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase | Qt.ImhSensitiveData
                    Layout.fillWidth: true
                    onTextChanged: page.errorText = ""
                }

                SectionTitle {
                    text: "NOMBRE DE ESTE DISPOSITIVO"
                }
                AppTextField {
                    id: deviceNameField
                    text: sync.defaultDeviceName
                    maximumLength: 40
                    Layout.fillWidth: true
                }

                AppButton {
                    text: sync.busy ? "CONECTANDO..." : "CONECTAR"
                    primary: true
                    enabled: !sync.busy && invitationField.text.length > 0
                    Layout.fillWidth: true
                    onClicked: {
                        page.errorText = "";
                        sync.link(invitationField.text, deviceNameField.text);
                    }
                }

                BodyText {
                    opacity: 0.6
                    text: "El servidor solo recibe tu bóveda cifrada. Nunca ve la contraseña maestra."
                }
            }

            // --- Conectado ---

            ColumnLayout {
                visible: sync.linked
                Layout.fillWidth: true
                Layout.topMargin: 16 * page.scaleFactor
                spacing: 12 * page.scaleFactor

                BodyText {
                    text: "Conectado como " + sync.account + " en " + sync.server
                }
                BodyText {
                    text: sync.statusText
                    color: sync.hasError || sync.needsPassword ? "#ff5555" : Theme.accent
                }

                AppButton {
                    visible: !sync.needsPassword
                    text: "SINCRONIZAR AHORA"
                    primary: true
                    Layout.fillWidth: true
                    onClicked: sync.syncNow()
                }
                AppButton {
                    visible: sync.needsPassword
                    text: "ESCRIBIR LA CONTRASEÑA"
                    primary: true
                    Layout.fillWidth: true
                    onClicked: page.Window.window.askAccountPassword()
                }
            }

            ColumnLayout {
                visible: page.canManage
                Layout.fillWidth: true
                spacing: 12 * page.scaleFactor

                SectionTitle {
                    text: "DISPOSITIVOS"
                }

                Repeater {
                    model: sync.devices

                    RowLayout {
                        id: deviceRow
                        required property var modelData
                        Layout.fillWidth: true

                        ColumnLayout {
                            spacing: 2
                            Layout.fillWidth: true

                            BodyText {
                                text: deviceRow.modelData.name + (deviceRow.modelData.current ? " (este)" : "")
                                textFormat: Text.PlainText
                            }
                            BodyText {
                                text: "Última conexión: " + deviceRow.modelData.lastSeen
                                opacity: 0.55
                                font.pixelSize: 10 * page.scaleFactor
                            }
                        }
                        AppButton {
                            visible: !deviceRow.modelData.current
                            enabled: !sync.busy
                            text: "Quitar"
                            accentColor: "#ff5555"
                            onClicked: {
                                revokeDialog.deviceId = deviceRow.modelData.id;
                                revokeDialog.deviceName = deviceRow.modelData.name;
                                revokeDialog.open();
                            }
                        }
                    }
                }

                AppButton {
                    text: "AÑADIR DISPOSITIVO"
                    enabled: !sync.busy
                    Layout.fillWidth: true
                    onClicked: {
                        page.errorText = "";
                        sync.createInvitation();
                    }
                }

                ColumnLayout {
                    visible: page.invitation.length > 0
                    Layout.fillWidth: true
                    spacing: 8 * page.scaleFactor

                    BodyText {
                        text: "Pega esto en Crusader en tu otro dispositivo. Dura 10 minutos y sirve una vez. Es solo para ti: da acceso a tu cuenta."
                    }
                    AppTextField {
                        text: page.invitation
                        readOnly: true
                        font.pixelSize: 10 * page.scaleFactor
                        Layout.fillWidth: true
                    }
                    AppButton {
                        id: copyButton
                        text: copiedTimer.running ? "COPIADA" : "COPIAR"
                        Layout.fillWidth: true
                        onClicked: {
                            clipboardHelper.text = page.invitation;
                            clipboardHelper.selectAll();
                            clipboardHelper.copy();
                            copiedTimer.restart();
                        }
                        Timer {
                            id: copiedTimer
                            interval: 1500
                        }
                    }
                }
            }

            AppButton {
                visible: page.canManage
                enabled: !sync.busy
                text: "BORRAR VERSIONES ANTERIORES"
                Layout.fillWidth: true
                onClicked: deleteOldDialog.open()
            }
            BodyText {
                visible: page.oldVersionsDeleted
                text: "Hecho: en el servidor solo queda la versión actual."
                color: Theme.accent
            }

            BodyText {
                visible: text.length > 0
                text: page.errorText
                color: "#ff5555"
            }

            AppButton {
                visible: sync.linked
                text: "DESCONECTAR ESTE DISPOSITIVO"
                accentColor: "#ff5555"
                Layout.fillWidth: true
                Layout.topMargin: 16 * page.scaleFactor
                Layout.bottomMargin: 24 * page.scaleFactor
                onClicked: unlinkDialog.open()
            }
        }
    }
}
