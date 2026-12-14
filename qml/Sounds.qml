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
        return files[name] !== undefined
    }

    // Qt's sound only starts once your PC has somewhere to play it. Started
    // at login (the ReDash360 session), the dashboard can be up before
    // PipeWire has made your outputs, and Qt doesn't notice them arriving:
    // every sound would play into nothing until the dashboard restarted. So
    // wait until pactl (AudioSettings) has the output sound goes to, then a
    // second more for it to settle. With no pactl, start after a while anyway
    readonly property bool outputThere: AudioSettings.outputs.some(output => output.current
                                                                    && output.name !== "auto_null")
    property bool gaveUpWaiting: false

    onOutputThereChanged: if (outputThere) settle.start()
    onGaveUpWaitingChanged: if (gaveUpWaiting) sounds.start()

    property Timer settle: Timer {
        interval: 1000
        onTriggered: sounds.start()
    }

    property Timer lookAgain: Timer {
        property int tries: 0
        interval: 1000
        repeat: true
        running: sounds.bank === null && !sounds.outputThere && !sounds.gaveUpWaiting
        onTriggered: {
            if (++tries >= 15)
                sounds.gaveUpWaiting = true
            else
                AudioSettings.refresh()
        }
    }

    // The players live in SoundBank.qml, so a PC without Qt Multimedia only
    // loses the sounds instead of the whole dashboard
    property QtObject bank: null

    function start() {
        if (bank !== null)
            return
        const component = Qt.createComponent("SoundBank.qml")
        if (component.status === Component.Ready)
            bank = component.createObject(sounds, { files: Qt.binding(() => sounds.files),
                                              volume: Qt.binding(() => sounds.volume),
                                              keepAwake: Qt.binding(() => sounds.keepAwake),
                                              output: Qt.binding(() => AudioSettings.output) })
        else
            console.warn("Sounds off, Qt Multimedia is missing:", component.errorString())
        checkAgain.start()
    }

    Component.onCompleted: if (outputThere) settle.start()

    // PipeWire can cut the sound off from every output (when it restarts at
    // login), and Qt never connects it again. Then the players are made again
    // from scratch, which gives Qt a new connection. A few tries at most,
    // until it's connected again
    function restart() {
        if (bank === null)
            return
        console.log("Sounds: starting the sound again")
        bank.destroy()
        bank = null
        startAgain.start()
    }

    property Timer startAgain: Timer {
        interval: 500                           // once the old players are really gone
        onTriggered: sounds.start()
    }

    // Once Qt has started its sound: is it connected, and loud enough?
    property Timer checkAgain: Timer {
        interval: 3000
        onTriggered: AudioSettings.refresh()
    }

    property Timer reconnect: Timer {
        property int tries: 0
        interval: 4000
        repeat: true
        triggeredOnStart: true
        running: AudioSettings.soundCutOff && Preferences.soundEffects
        onRunningChanged: if (!running) tries = 0
        onTriggered: {
            if (tries < 3 && sounds.bank !== null) {
                tries++
                sounds.restart()
            }
        }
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