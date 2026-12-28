import QtQuick
import QtQuick.Controls
import QtCore
import Crusader

ApplicationWindow {
    id: window

    // mobileUi (ver main.cpp): interfaz de movil. En un PC solo se usa para
    // desarrollarla, en una ventana con forma de telefono.
    readonly property bool isPhone: Qt.platform.os === "android" || Qt.platform.os === "ios"
    readonly property bool phoneWindow: mobileUi && !isPhone
    readonly property real phoneWidth: Math.max(320, Math.min(480, Screen.desktopAvailableWidth * 0.28))
    readonly property real phoneHeight: Math.min(Screen.desktopAvailableHeight * 0.85, phoneWidth * 19.5 / 9)

    minimumWidth: phoneWindow ? phoneWidth : (mobileUi ? 0 : 820)
    minimumHeight: phoneWindow ? phoneHeight : (mobileUi ? 0 : 520)
    maximumWidth: phoneWindow ? phoneWidth : 16777215
    maximumHeight: phoneWindow ? phoneHeight : 16777215

    readonly property real scaleFactor: mobileUi ? Math.max(0.85, Math.min(1.3, width / 400)) : 1.1

    visible: true
    title: "Crusader"
    color: Theme.background
    palette.placeholderText: "#777777"

    Settings {
        id: windowSettings
        category: "Window"
    }

    Component.onCompleted: {
        if (phoneWindow) {
            width = phoneWidth;
            height = phoneHeight;
        } else if (!mobileUi) {
            width = Math.min(Screen.desktopAvailableWidth, windowSettings.value("width", 1060));
            height = Math.min(Screen.desktopAvailableHeight, windowSettings.value("height", 700));
            if (windowSettings.value("maximized", "false").toString() === "true")
                showMaximized();
        }
    }

    // En Android, el gesto/boton "atras" del sistema llega aqui y por defecto
    // cierra la app: si hay algo debajo en la pila, vuelve a eso.
    onClosing: close => {
        if (mobileUi) {
            if (stackView.depth > 1) {
                close.accepted = false;
                stackView.pop();
            }
            return;
        }
        var maximized = visibility === Window.Maximized;
        windowSettings.setValue("maximized", maximized);
        if (!maximized) {
            windowSettings.setValue("width", width);
            windowSettings.setValue("height", height);
        }
    }

    // --- Navegacion ---
    //
    // Las paginas piden aqui a donde ir, sin saber si estan en el movil (una
    // pagina cada vez, en stackView) o en escritorio (dentro de DesktopHome).

    readonly property var desktopHome: !mobileUi && vault.isUnlocked ? stackView.currentItem : null

    // replace(null, ...) vacia la pila: no se puede volver atras desde aqui.
    function showHome() {
        stackView.replace(null, mobileUi ? "EntriesPage.qml" : "DesktopHome.qml");
    }
    function goBack() {
        if (desktopHome)
            desktopHome.goBack();
        else
            stackView.pop();
    }
    function showSettings() {
        if (desktopHome)
            desktopHome.showSettings();
        else
            stackView.push("SettingsPage.qml");
    }
    function showSync() {
        if (desktopHome)
            desktopHome.showSync();
        else
            stackView.push("SyncPage.qml");
    }
    function showEntry(id) {
        if (desktopHome)
            desktopHome.showEntry(id);
        else
            stackView.push("EntryDetailPage.qml", {
                entryId: id
            });
    }
    function newEntry() {
        if (desktopHome)
            desktopHome.newEntry();
        else
            stackView.push("AddEntryPage.qml");
    }
    function editEntry(id) {
        if (desktopHome)
            desktopHome.editEntry(id);
        else
            stackView.push("AddEntryPage.qml", {
                editingEntryId: id
            });
    }
    // id vacio si la cuenta es nueva.
    function entrySaved(id) {
        if (desktopHome)
            desktopHome.entrySaved(id);
        else
            showHome();
    }
    function entryRemoved() {
        if (desktopHome)
            desktopHome.closeEntry();
        else
            showHome();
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

        title: "Contraseña maestra de la cuenta"
        confirmText: checkTimer.running ? "Comprobando..." : "Continuar"
        confirmEnabled: accountPasswordField.text.length > 0 && !checkTimer.running
        onOpened: accountPasswordField.forceActiveFocus()
        onClosed: accountPasswordField.text = ""

        contentItem: Column {
            spacing: 12

            Label {
                width: parent.width
                text: "La bóveda del servidor tiene otra contraseña maestra, quizá porque la has cambiado en otro dispositivo. Escríbela: a partir de ahora será también la de aquí."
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
