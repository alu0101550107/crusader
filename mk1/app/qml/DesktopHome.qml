import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Crusader

// Pantalla principal en escritorio: menu, lista de cuentas y detalle a la vez.
// Main.qml le reenvia la navegacion que piden las paginas.
Page {
    id: home

    readonly property real scaleFactor: Window.window?.scaleFactor ?? 1

    // Cuenta abierta a la derecha; vacio si no hay o es una nueva.
    property string selectedId: ""
    property string lastAddedId: ""

    readonly property bool editing: detailStack.currentItem?.isEntryForm ?? false

    Component.onCompleted: vault.entries.filterText = ""

    function showSection(index) {
        sections.currentIndex = index;
    }
    function showSettings() {
        showSection(2);
    }
    function showSync() {
        showSection(1);
    }

    function showEntry(id) {
        showSection(0);
        if (id === selectedId && !editing)
            return;
        guardEdits(() => {
            selectedId = id;
            detailStack.replace(null, "EntryDetailPage.qml", {
                entryId: id
            }, StackView.Immediate);
        });
    }
    function newEntry() {
        showSection(0);
        guardEdits(() => {
            selectedId = "";
            detailStack.replace(null, "AddEntryPage.qml", {}, StackView.Immediate);
        });
    }
    function editEntry(id) {
        detailStack.push("AddEntryPage.qml", {
            editingEntryId: id
        }, StackView.Immediate);
    }
    function entrySaved(id) {
        selectedId = id.length > 0 ? id : lastAddedId;
        detailStack.replace(null, "EntryDetailPage.qml", {
            entryId: selectedId
        }, StackView.Immediate);
    }
    function closeEntry() {
        selectedId = "";
        detailStack.replace(null, emptyDetail, {}, StackView.Immediate);
    }
    function goBack() {
        guardEdits(() => {
            if (detailStack.depth > 1)
                detailStack.pop(StackView.Immediate);
            else
                closeEntry();
        });
    }

    // Ejecuta action, preguntando antes si se perderia algo a medio escribir.
    function guardEdits(action) {
        if (editing && detailStack.currentItem.dirty) {
            discardDialog.action = action;
            discardDialog.open();
        } else {
            action();
        }
    }

    AppDialog {
        id: discardDialog
        property var action: null
        title: "¿Descartar los cambios?"
        confirmText: "Descartar"
        accentColor: "#ff5555"
        onAccepted: action()

        contentItem: Label {
            text: "Lo que has escrito en esta cuenta no se ha guardado."
            color: Theme.foreground
            font.family: Theme.fontFamily
            font.pixelSize: 12 * home.scaleFactor
            wrapMode: Text.WordWrap
        }
    }

    Connections {
        target: vault
        function onEntryAdded(id) {
            home.lastAddedId = id;
        }
    }

    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: {
            home.showSection(0);
            searchField.forceActiveFocus();
            searchField.selectAll();
        }
    }
    Shortcut {
        sequences: [StandardKey.New]
        onActivated: home.newEntry()
    }
    Shortcut {
        sequence: "Ctrl+L"
        onActivated: vault.lock()
    }
    Shortcut {
        sequence: "Escape"
        enabled: home.editing && sections.currentIndex === 0
        onActivated: home.goBack()
    }

    background: Rectangle {
        color: Theme.background
    }

    component MenuItem: ItemDelegate {
        id: item
        property string symbol: ""
        property bool active: false
        property bool isSync: false
        property string hint: ""

        Layout.fillWidth: true
        implicitHeight: 42 * home.scaleFactor

        ToolTip.visible: hovered && hint.length > 0
        ToolTip.delay: 600
        ToolTip.text: hint

        contentItem: RowLayout {
            spacing: 10

            SyncIcon {
                visible: item.isSync
                warning: sync.hasError || sync.needsPassword
                color: warning ? "#ff5555" : (sync.linked || item.active ? Theme.accent : Theme.foreground)
                implicitWidth: 16 * home.scaleFactor
                Layout.leftMargin: 3 * home.scaleFactor
                Layout.rightMargin: 3 * home.scaleFactor
            }
            Text {
                visible: !item.isSync
                text: item.symbol
                color: Theme.foreground
                font.pixelSize: 16 * home.scaleFactor
                horizontalAlignment: Text.AlignHCenter
                Layout.preferredWidth: 22 * home.scaleFactor
            }
            Text {
                text: item.text
                color: item.active ? Theme.accent : Theme.foreground
                font.family: Theme.fontFamily
                font.pixelSize: 12 * home.scaleFactor
                font.bold: item.active
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }
        background: Rectangle {
            radius: 6
            color: item.active ? "#1c1c1c" : (item.hovered || item.visualFocus ? "#161616" : "transparent")
        }
    }

    component Separator: Rectangle {
        color: "#262626"
        implicitWidth: 1
        Layout.fillHeight: true
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // --- Menu ---

        ColumnLayout {
            Layout.preferredWidth: 176 * home.scaleFactor
            Layout.fillWidth: false
            Layout.fillHeight: true
            Layout.margins: 10
            spacing: 4

            Label {
                text: "CRUSADER"
                font.family: Theme.fontFamily
                font.bold: true
                font.letterSpacing: 4
                font.pixelSize: 15 * home.scaleFactor
                color: Theme.accent
                Layout.margins: 8
                Layout.bottomMargin: 16
            }
            MenuItem {
                text: "Cuentas"
                symbol: "🔑"
                active: sections.currentIndex === 0
                onClicked: home.showSection(0)
            }
            MenuItem {
                text: "Sincronización"
                isSync: true
                hint: sync.statusText
                active: sections.currentIndex === 1
                onClicked: home.showSync()
            }
            MenuItem {
                text: "Ajustes"
                symbol: "⚙"
                active: sections.currentIndex === 2
                onClicked: home.showSettings()
            }
            Item {
                Layout.fillHeight: true
            }
            MenuItem {
                text: "Bloquear"
                symbol: "🔒"
                hint: "Ctrl+L"
                onClicked: vault.lock()
            }
        }

        Separator {}

        StackLayout {
            id: sections
            Layout.fillWidth: true
            Layout.fillHeight: true

            // --- Cuentas ---

            SplitView {
                orientation: Qt.Horizontal

                handle: Rectangle {
                    id: splitHandle
                    implicitWidth: 5
                    color: SplitHandle.hovered || SplitHandle.pressed ? Theme.accent : "#1c1c1c"
                }

                ColumnLayout {
                    SplitView.preferredWidth: 320 * home.scaleFactor
                    SplitView.minimumWidth: 240 * home.scaleFactor
                    SplitView.maximumWidth: 480 * home.scaleFactor
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: 12
                        Layout.bottomMargin: 0
                        spacing: 8

                        AppTextField {
                            id: searchField
                            placeholderText: "Buscar (Ctrl+F)"
                            Layout.fillWidth: true
                            onTextChanged: vault.entries.filterText = text
                            Keys.onDownPressed: entriesList.focusFirst()
                            Keys.onReturnPressed: entriesList.focusFirst()
                            Keys.onEscapePressed: clear()
                        }
                        AppButton {
                            text: "+"
                            primary: true
                            font.pixelSize: 18
                            implicitWidth: searchField.height
                            implicitHeight: searchField.height
                            padding: 0
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            ToolTip.text: "Nueva cuenta (Ctrl+N)"
                            onClicked: home.newEntry()
                        }
                    }

                    ListView {
                        id: entriesList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.leftMargin: 12
                        Layout.rightMargin: 12
                        spacing: 8
                        clip: true
                        currentIndex: -1
                        model: vault.entries
                        ScrollBar.vertical: ScrollBar {}

                        function focusFirst() {
                            if (count === 0)
                                return;
                            currentIndex = 0;
                            forceActiveFocus();
                        }

                        Keys.onReturnPressed: if (currentItem)
                            home.showEntry(currentItem.entryId)
                        Keys.onUpPressed: event => {
                            if (currentIndex <= 0)
                                searchField.forceActiveFocus();
                            else
                                event.accepted = false;
                        }

                        delegate: EntryRow {
                            required property int index
                            width: entriesList.width
                            selected: entryId === home.selectedId
                            current: entriesList.activeFocus && entriesList.currentIndex === index
                            onClicked: home.showEntry(entryId)
                        }

                        Label {
                            anchors.centerIn: parent
                            width: parent.width * 0.8
                            visible: entriesList.count === 0
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: searchField.text.length > 0 ? "Ninguna cuenta coincide." : "Todavía no tienes ninguna cuenta guardada."
                            color: Theme.foreground
                            opacity: 0.5
                            font.family: Theme.fontFamily
                            font.pixelSize: 12 * home.scaleFactor
                        }
                    }
                }

                StackView {
                    id: detailStack
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 320 * home.scaleFactor
                    initialItem: emptyDetail
                }
            }

            // --- Sincronizacion y ajustes ---

            SyncPage {}
            SettingsPage {}
        }
    }

    Component {
        id: emptyDetail

        Page {
            background: AppBackground {}

            Label {
                anchors.centerIn: parent
                width: parent.width * 0.7
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: "Elige una cuenta de la lista\no crea una con Ctrl+N"
                color: Theme.foreground
                opacity: 0.6
                font.family: Theme.fontFamily
                font.pixelSize: 13 * home.scaleFactor
            }
        }
    }
}
