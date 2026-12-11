import QtQuick

// A screen that's only made when you open it, and let go again a little
// while after you're back on the dashboard with nothing open, so the screens
// you aren't using don't take up memory (Main.qml has one for each).
//
//   LazyScreen { id: shelf; sourceComponent: Component { GameShelf {} } }
//   shelf.get().open()          // makes it first if it isn't there
//   shelf.shown                 // open right now (instead of shelf.visible)
//   shelf.close()               // closes it if it's open
//   shelf.item                  // the screen, or null while it isn't made
Loader {
    id: lazy
    active: false

    // Open right now
    readonly property bool shown: item !== null && (item as Item).visible

    // Nothing else is open (Main.qml): only then is a closed screen let go,
    // so one that opened another (My Games, then a game's details) is still
    // there to go back to
    property bool idle: true

    // Busy with something that has to finish first (an add-on installing,
    // an app uninstalling): it stays until that's done
    property bool keep: false

    // The screen, made now if it isn't there yet
    function get() {
        active = true
        return item
    }

    // Close it if it's open
    function close() {
        if (shown)
            item.close()
    }

    // Let go 10 seconds after it's no longer needed, so going straight back
    // in doesn't have to make it again
    Timer {
        interval: 10000
        running: lazy.active && !lazy.shown && !lazy.keep && lazy.idle
        onTriggered: lazy.active = false
    }
}