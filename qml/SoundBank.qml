import QtQuick
import QtMultimedia
import Qt.labs.folderlistmodel

// One player for every .wav in the sounds folder, found by name ("move" plays
// move.wav). Files you add or remove while it's running are picked up too.
QtObject {
    id: bank

    property string folder
    property real volume: 1

    // Bluetooth headphones go to sleep a few seconds after the last sound,
    // and take longer to wake up than a click lasts, so they'd miss every
    // one. While this is on, a silent loop keeps them listening
    property bool keepAwake: false

    property var players: ({})

    function play(name) {
        const player = players[name]
        if (player && player.status === SoundEffect.Ready)
            player.play()
    }

    property FolderListModel wavs: FolderListModel {
        folder: bank.folder
        nameFilters: ["*.wav"]
        showDirs: false
        caseSensitive: false
    }

    property Instantiator files: Instantiator {
        model: bank.wavs

        delegate: SoundEffect {
            required property string fileBaseName
            required property url fileUrl
            volume: bank.volume
            source: fileUrl
        }

        onObjectAdded: (index, player) => bank.players[player.fileBaseName.toLowerCase()] = player
        onObjectRemoved: (index, player) => delete bank.players[player.fileBaseName.toLowerCase()]
    }

    // The silent loop: any of the sounds, muted (it plays nothing, but the
    // headphones hear something's playing)
    property SoundEffect awake: SoundEffect {
        source: bank.wavs.count > 0 ? bank.wavs.get(0, "fileUrl") : ""
        loops: SoundEffect.Infinite
        muted: true

        readonly property bool wanted: bank.keepAwake && status === SoundEffect.Ready
        onWantedChanged: wanted ? play() : stop()
    }
}