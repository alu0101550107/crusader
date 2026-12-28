import QtQuick
import QtQuick.Controls
import Crusader

ApplicationWindow {
    id: window

    readonly property bool isMobilePlatform: Qt.platform.os === "android" || Qt.platform.os === "ios"

    readonly property real minWindowWidth: 320
    readonly property real maxWindowWidth: 480
    readonly property real phoneAspectRatio: 19.5 / 9

    width: isMobilePlatform ? undefined : Math.max(minWindowWidth, Math.min(maxWindowWidth, Screen.desktopAvailableWidth * 0.28))
    height: isMobilePlatform ? undefined : Math.min(Screen.desktopAvailableHeight * 0.85, width * phoneAspectRatio)

    minimumWidth: isMobilePlatform ? undefined : width
    maximumWidth: isMobilePlatform ? undefined : width
    minimumHeight: isMobilePlatform ? undefined : height
    maximumHeight: isMobilePlatform ? undefined : height

    readonly property real referenceWidth: 400
    readonly property real scaleFactor: Math.max(0.85, Math.min(1.3, width / referenceWidth))

    visible: true
    title: "Crusader"
    color: Theme.background

    // Gesto/boton "atras" del sistema en Android: por defecto cierra la
    // app entera. Si hay algo debajo en la pila, en vez de eso se hace
    // pop() -- exactamente igual que si hubieras pulsado el boton "<" de
    // la propia pagina. Con la pila a nivel 1 (login/lista principal, que
    // es un estado "raiz" tras cada replace(null, ...) -- ver
    // LoginPage.qml, SetupPage.qml, EntriesPage.qml, AddEntryPage.qml) se
    // deja el comportamiento normal de Android (minimizar/cerrar la app).
    onClosing: close => {
        if (stackView.depth > 1) {
            close.accepted = false;
            stackView.pop();
        }
    }

    // Unico sitio que lleva al login al bloquear, sea con el candado o por
    // el bloqueo automatico (AutoLocker). target: null vacia la pila entera
    // para que nada quede accesible con "atras"; Immediate evita que el
    // contenido se siga viendo durante el fade.
    Connections {
        target: vault
        function onIsUnlockedChanged() {
            if (!vault.isUnlocked)
                stackView.replace(null, "LoginPage.qml", {}, StackView.Immediate);
        }
        // La huella guarda la contraseña anterior, que ya no abre la boveda.
        function onMasterPasswordChanged() {
            if (biometric.enabled)
                biometric.disable();
        }
    }

    Connections {
        target: sync
        function onVaultImported() {
            stackView.replace(null, "LoginPage.qml");
        }
        function onAccountHasNoVault() {
            stackView.replace(null, "SetupPage.qml");
        }
        function onStatusChanged() {
            // Solo pregunta una vez; despues queda el boton de SyncPage.
            if (sync.needsPassword && !accountPasswordDialog.asked)
                window.askAccountPassword();
            accountPasswordDialog.asked = sync.needsPassword;
            if (!sync.needsPassword)
                accountPasswordDialog.close();
        }
    }

    function askAccountPassword() {
        accountPasswordDialog.errorText = "";
        accountPasswordDialog.open();
    }

    AppDialog {
        id: accountPasswordDialog

        property bool asked: false
        property string errorText: ""

        parent: Overlay.overlay
        title: "Contraseña maestra de la cuenta"
        confirmText: checkTimer.running ? "Comprobando..." : "Continuar"
        confirmEnabled: accountPasswordField.text.length > 0 && !checkTimer.running
        onOpened: accountPasswordField.forceActiveFocus()
        onClosed: accountPasswordField.text = ""

        contentItem: Column {
            spacing: 12

            Label {
                width: parent.width
                text: "La bóveda del servidor tiene otra contraseña maestra. Escríbela para juntarla con la de este dispositivo. A partir de entonces, será también la de aquí."
                color: Theme.foreground
                font.family: Theme.fontFamily
                font.pixelSize: 12 * window.scaleFactor
                wrapMode: Text.WordWrap
            }
            AppTextField {
                id: accountPasswordField
                width: parent.width
                placeholderText: "Contraseña maestra"
                echoMode: TextInput.Password
                onTextChanged: if (text.length > 0)
                    accountPasswordDialog.errorText = ""
            }
            Label {
                width: parent.width
                visible: text.length > 0
                text: accountPasswordDialog.errorText
                color: "#ff5555"
                font.family: Theme.fontFamily
                font.pixelSize: 12 * window.scaleFactor
                wrapMode: Text.WordWrap
            }
        }

        // Sigue abierto hasta saber si la contraseña vale. El Timer deja pintar
        // "Comprobando...": submitPassword() bloquea.
        closeOnConfirm: false
        onConfirmed: checkTimer.start()

        Timer {
            id: checkTimer
            interval: 50
            onTriggered: {
                if (!sync.submitPassword(accountPasswordField.text)) {
                    accountPasswordField.text = "";
                    accountPasswordDialog.errorText = "Contraseña incorrecta";
                }
            }
        }
    }

    StackView {
        id: stackView
        anchors.fill: parent
        initialItem: vault.vaultExists ? "LoginPage.qml" : "SetupPage.qml"

        // Fade simple en vez del slide completo por defecto -- se aplica a
        // push()/pop()/replace() de cualquier pagina, porque estas
        // propiedades viven en el StackView, no en cada Page.
        pushEnter: Transition {
            NumberAnimation {
                property: "opacity"
                from: 0
                to: 1
                duration: 220
                easing.type: Easing.OutCubic
            }
        }
        pushExit: Transition {
            NumberAnimation {
                property: "opacity"
                from: 1
                to: 0
                duration: 220
                easing.type: Easing.InCubic
            }
        }
        popEnter: Transition {
            NumberAnimation {
                property: "opacity"
                from: 0
                to: 1
                duration: 220
                easing.type: Easing.OutCubic
            }
        }
        popExit: Transition {
            NumberAnimation {
                property: "opacity"
                from: 1
                to: 0
                duration: 220
                easing.type: Easing.InCubic
            }
        }
        replaceEnter: Transition {
            NumberAnimation {
                property: "opacity"
                from: 0
                to: 1
                duration: 220
                easing.type: Easing.OutCubic
            }
        }
        replaceExit: Transition {
            NumberAnimation {
                property: "opacity"
                from: 1
                to: 0
                duration: 220
                easing.type: Easing.InCubic
            }
        }
    }
}
