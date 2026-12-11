pragma Singleton
import QtQuick

// The dashboard's sounds. Put WAV files in ~/.local/share/ReDash360/sounds named:
//   move.wav         moving between tiles, games and menu items
//   tab.wav          switching tabs (LB / RB)
//   select.wav       A
//   back.wav         B
//   guide-open.wav   the Guide opening
//   guide-close.wav  the Guide closing
//   notification.wav a notification popping up
//   achievement.wav  an achievement unlocking (notification.wav without it)
// A missing file is just silence, so you can add them one at a time. A sound
// pack goes in a folder of its own in there, with those names or as a Steam
// Deck sound pack, and Settings > Preferences > Sound Pack picks it (SoundPacks).
QtObject {
    id: sounds

    // The chosen pack's files, by name; a pack that's gone: your own sounds
    readonly property var files: {
        SoundPacks.revision                     // look again after the folder changes
        const pack = SoundPacks.sounds(Preferences.shownSoundPack)
        if (Object.keys(pack).length > 0)
            return pack
        return SoundPacks.sounds("")
    }

    // Preferences > Sound Effects Volume, squared so each step sounds about as big
    readonly property real volume: Math.pow(Preferences.soundVolume / 100, 2)

    // Bluetooth headphones or a speaker connected, and you're on the dashboard
    // (or the Guide): keep them awake so they don't miss the start of each
    // sound. In a game, its own sound does that
    readonly property bool keepAwake: Preferences.soundEffects && Bluetooth.audioConnected
                                      && Qt.application.state === Qt.ApplicationActive

    // How many sounds have played; lets a sound played on purpose (like the
    // Guide closing) win over the automatic one for the same key press
    property int played: 0

    function play(name) {
        played++
        if (bank && Preferences.soundEffects)
            bank.play(name)
    }

    // Whether there's a file for this sound
    function has(name) {
        return bank !== null && bank.has(name)
    }

    // The players live in SoundBank.qml, so a PC without Qt Multimedia only
    // loses the sounds instead of the whole dashboard
    property QtObject bank: null

    Component.onCompleted: {
        const component = Qt.createComponent("SoundBank.qml")
        if (component.status === Component.Ready)
            bank = component.createObject(sounds, { files: Qt.binding(() => sounds.files),
                                              volume: Qt.binding(() => sounds.volume),
                                              keepAwake: Qt.binding(() => sounds.keepAwake) })
        else
            console.warn("Sounds off, Qt Multimedia is missing:", component.errorString())
    }

    // Every key press, before the dashboard reacts to it. Once it has, play a
    // sound only if something actually changed: no "move" when you're already
    // at the edge, no "back" when there's nothing to go back from
    function keyPressed(window, key) {
        let name
        if (key === Qt.Key_Up || key === Qt.Key_Down || key === Qt.Key_Left || key === Qt.Key_Right)
            name = "move"
        else if (key === Qt.Key_Q || key === Qt.Key_E)
            name = "tab"
        else if (key === Qt.Key_Escape)
            name = "back"
        else if (key === Qt.Key_Return || key === Qt.Key_Enter) {
            play("select")
            return
        } else {
            return
        }

        const focusBefore = window.activeFocusItem
        const indexBefore = focusBefore ? focusBefore.currentIndex : undefined
        const playedBefore = played
        Qt.callLater(function() {
            if (played !== playedBefore)
                return                          // that key already made its own sound
            const focusNow = window.activeFocusItem
            const indexNow = focusNow ? focusNow.currentIndex : undefined
            if (focusNow !== focusBefore || indexNow !== indexBefore)
                play(name)
        })
    }

    property Connections keys: Connections {
        target: Pointer
        function onKeyPressed(window, key) { sounds.keyPressed(window, key) }
    }
}