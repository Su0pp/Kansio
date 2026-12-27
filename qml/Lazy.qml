import QtQuick

// Something that's only made once it's needed, for the many dialogs that most sessions never
// open. get() makes it; `item` is null until then.
//     Lazy { id: settings; SettingsDialog { ... } }      settings.get().show()
QtObject {
    id: root

    default property Component source
    // What it's made inside of
    required property Item host
    property var item: null
    readonly property bool visible: item !== null && item.visible
    readonly property bool opened: item !== null && item.opened

    function get() {
        if (!item) item = source.createObject(host)
        return item
    }
}
