import QtQuick
import QtQuick.Controls
import QtCore

ApplicationWindow {
      id: window
      readonly property QtObject sounds: Sounds

      width: 1280
      height: 720
      visibility: Window.FullScreen
      title: "ReDash360"
      background: Rectangle {
            gradient: Gradient{
                  GradientStop{position: 0.00; color: "#525357"}
                  GradientStop{position: 0.20; color: "#65666a"}
                  GradientStop{position: 0.40; color: "#808185"}
                  GradientStop{position: 0.60; color: "#a0a0a2"}
                  GradientStop{position: 0.78; color: "#b3b3b5"}
                  GradientStop{position: 0.88; color: "#acadaf"}
                  GradientStop{position: 1.00; color: "#8a8b8f"}
            }

            Image{
                  id: backgroundPicture
                  anchors.fill: parent
                  source: Preferences.shownBackground
                  retainWhileLoading: true      // no grey flash while switching pictures
                  fillMode: Image.PreserveAspectCrop
                  asynchronous: true
                  sourceSize.width: 1920
            }
      }

      Shortcut{
            sequence: "Home"
            onActivated: {
                  if(guide.visible){
                        guide.close()
                  } else {
                        if(profileScreen.shown)
                              profileScreen.close()
                        if(gameDetails.shown)
                              gameDetails.close()
                        if(shelf.shown)
                              shelf.close()
                        if(appShelf.shown)
                              appShelf.close()
                        if(recentShelf.shown)
                              recentShelf.close()
                        if(pinShelf.shown)
                              pinShelf.close()
                        if(networkScreen.shown)
                              networkScreen.close()
                        if(bluetoothScreen.shown)
                              bluetoothScreen.close()
                        if(storageScreen.shown)
                              storageScreen.close()
                        if(controllersScreen.shown)
                              controllersScreen.close()
                        if(systemScreen.shown)
                              systemScreen.close()
                        if(displaySoundScreen.shown)
                              displaySoundScreen.close()
                        if(preferencesScreen.shown)
                              preferencesScreen.close()
                        if(searchScreen.shown)
                              searchScreen.close()
                        if(newsScreen.shown)
                              newsScreen.close()
                        if(addOnsScreen.shown)
                              addOnsScreen.close()
                        if(powerMenu.visible)
                              powerMenu.close()
                        if(signOutCard.visible)
                              signOutCard.close()
                        if(getAppCard.visible)
                              getAppCard.close()
                        if(updateScreen.shown)
                              updateScreen.close()
                        if(updateCard.visible)
                              updateCard.close()
                        if(restartCard.visible)
                              restartCard.close()
                        guide.open()
                  }
            }
      }

      Shortcut{
            sequence: "Q"
            onActivated: pages.decrementCurrentIndex()
            enabled: !window.subScreenOpen && !guide.visible && !window.cardOpen
      }

      Shortcut{
            sequence: "E"
            onActivated: pages.incrementCurrentIndex()
            enabled: !window.subScreenOpen && !guide.visible && !window.cardOpen
      }

      Shortcut{
            sequence: "Esc"
            onActivated: pages.currentIndex = 1
            enabled: !window.subScreenOpen && !guide.visible && !window.cardOpen
      }


      readonly property var tabs: [
            {name: "search", file: "Search.qml"},
            {name: "home", file: "Home.qml"},
            {name: "social", file: "Social.qml"},
            {name: "games", file: "Games.qml"},
            {name: "apps", file: "Apps.qml"},
            {name: "settings", file: "Settings.qml"},
      ]

      readonly property int pageWidth: 1252
      readonly property int pageGap: 160
      readonly property bool subScreenOpen: shelf.shown || appShelf.shown || recentShelf.shown || pinShelf.shown || profileScreen.shown || gameDetails.shown || networkScreen.shown || bluetoothScreen.shown || storageScreen.shown || controllersScreen.shown || systemScreen.shown || displaySoundScreen.shown || preferencesScreen.shown || searchScreen.shown || newsScreen.shown || addOnsScreen.shown || updateScreen.shown
      readonly property bool cardOpen: powerMenu.visible || signOutCard.visible || getAppCard.visible
                                       || updateCard.visible || restartCard.visible
      readonly property Window guideOverlay: overlay

      // Bring the dashboard in front of whatever is running (e.g. a game),
      // or back from the desktop
      function showDashboard() {
            if (!window.visible)
                  window.showFullScreen()
            window.raise()
            window.requestActivate()
      }

      Connections{
            target: Launcher
            function onDesktopRequested() { window.hide() }
      }

      Item{
            id: canvas
            width: 1920
            height: 1080
            anchors.centerIn: parent
            scale: Math.min(window.width / width, window.height / height)

            Row{
                  id: tabRow
                  anchors.horizontalCenter: parent.horizontalCenter
                  y: 227                          // the line the tab names sit on (their baseline)
                  spacing: 58
                  opacity: window.subScreenOpen ? 0 : 1
                  Behavior on opacity { NumberAnimation { duration: 200 } }

                  Repeater{
                        id: tabRepeater
                        model: window.tabs

                        delegate: Text{
                              required property int index
                              required property var modelData

                              anchors.baseline: parent.top
                              text: modelData.name
                              font.pixelSize: 50
                              color: "white"
                              font.weight: Font.Light
                              opacity: index === pages.currentIndex ? 1.0 : 0.55
                              Behavior on opacity {NumberAnimation{duration: 200}}

                              TapHandler{onTapped: pages.currentIndex = index}
                        }
                  }
            }

            Profile{
                  id: profile
                  anchors.right: parent.right
                  anchors.rightMargin: 144
                  y: 63
                  opacity: window.subScreenOpen ? 0 : 1
                  Behavior on opacity { NumberAnimation { duration: 200 } }
            }

            ListView {
                  id: pages

                  anchors.top: parent.top
                  anchors.topMargin: 270
                  anchors.left: parent.left
                  anchors.right: parent.right
                  anchors.bottom: parent.bottom

                  focus: true

                  orientation: ListView.Horizontal
                  spacing: window.pageGap
                  model: window.tabs
                  Component.onCompleted: {
                        currentIndex = 1
                        started = true
                  }

                  // A swoosh for every tab change (LB / RB, the mouse, sliding off a
                  // page's edge, B back to home), but not for opening on home
                  property bool started: false
                  onCurrentIndexChanged: if (started) Sounds.play("tab")
                  cacheBuffer: 10000

                  snapMode: ListView.SnapOneItem
                  highlightRangeMode: ListView.StrictlyEnforceRange
                  preferredHighlightBegin: (width - window.pageWidth) / 2
                  preferredHighlightEnd: preferredHighlightBegin + window.pageWidth
                  highlightMoveDuration: 300

                  opacity: window.subScreenOpen ? 0 : 1
                  Behavior on opacity { NumberAnimation { duration: 200 } }

                  delegate: Loader{
                        id: page
                        required property int index
                        required property var modelData

                        width: window.pageWidth
                        height: pages.height
                        source: modelData.file
                        onLoaded: item.focus = true
                        opacity: ListView.isCurrentItem ? 1.0 : 0.35
                        Behavior on opacity {NumberAnimation {duration: 200}}

                        // Like the 360: the pages either side are shrunk down, and grow
                        // back to full size as they slide into the middle. How far this
                        // page is from the middle: 0 there, 1 a whole page away or more
                        readonly property real offset: x - pages.contentX - pages.preferredHighlightBegin
                        readonly property real away: Math.min(1, Math.abs(offset) / (window.pageWidth + window.pageGap))
                        readonly property real size: 1 - 0.15 * away

                        // Shrunk towards its outer edge, so as much of it peeks in as before
                        transform: Scale{
                              origin.x: page.offset > 0 ? 0 : page.width
                              origin.y: page.height / 2
                              xScale: page.size
                              yScale: page.size
                        }

                        MouseArea{
                              anchors.fill: parent
                              z: 1
                              visible: !page.ListView.isCurrentItem
                              hoverEnabled: true
                              onClicked: pages.currentIndex = page.index
                        }

                        Connections{
                              target: page.item
                              ignoreUnknownSignals: true
                              function onTabRequested(index) {pages.currentIndex = index}
                              function onShelfRequested() {shelf.get().open()}
                              function onPickGameRequested(callback) {shelf.get().pick(callback)}
                              function onAppsRequested() {appShelf.get().open()}
                              function onAppListRequested(title, apps) {appShelf.get().open(title, apps)}
                              function onPickAppRequested(title, apps, callback) {appShelf.get().pick(title, apps, callback)}
                              function onPowerRequested() {powerMenu.open()}
                              function onRecentsRequested(){recentShelf.get().open()}
                              function onPinsRequested(){pinShelf.get().open()}
                              function onProfileRequested() {profileScreen.get().open()}
                              function onNetworkRequested() {networkScreen.get().open()}
                              function onBluetoothRequested() {bluetoothScreen.get().open()}
                              function onStorageRequested() {storageScreen.get().open()}
                              function onControllersRequested() {controllersScreen.get().open()}
                              function onSystemRequested() {systemScreen.get().open()}
                              function onDisplaySoundRequested() {displaySoundScreen.get().open()}
                              function onPreferencesRequested() {preferencesScreen.get().open()}
                              function onSearchRequested() {searchScreen.get().open()}
                              function onAppSearchRequested() {searchScreen.get().open("apps")}
                              function onGameSearchRequested() {searchScreen.get().open("games")}
                              function onAddOnsRequested() {addOnsScreen.get().open()}
                              function onInstallRequested(name) {getAppCard.app = name; getAppCard.open()}
                              function onSignOutRequested() {signOutCard.open()}
                              function onNewsRequested(cards, index) {newsScreen.get().open(cards, index)}
                        }
                  }
            }

            Row{
                  id: hintBar
                  x: 180
                  y: 990
                  spacing: 40
                  opacity: window.subScreenOpen ? 0 : 1
                  Behavior on opacity { NumberAnimation { duration: 200 } }

                  ButtonHint{button: "A"; label: "Select"}

                  Repeater{
                        model: window.activeFocusItem && window.activeFocusItem.hints ? window.activeFocusItem.hints : []
                        delegate: ButtonHint{
                              required property var modelData
                              button: modelData.button
                              label: modelData.label
                        }
                  }

                  ButtonHint{
                        button: "B"
                        label: "Back"
                        visible: pages.currentIndex !== 1
                  }
            }

            // The screens that open over the tabs. Each one is only made when
            // it's opened, and let go again once you're back here with nothing
            // open (LazyScreen.qml): screen.get().open() opens one, screen.shown
            // says whether it's open, screen.close() closes it
            LazyScreen{
                  id: shelf
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{
                        GameShelf{
                              onDetailsRequested: (game) => gameDetails.get().open(game)
                        }
                  }
            }

            LazyScreen{
                  id: gameDetails
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{
                        GameDetails{
                              onAchievementsRequested: (appId) => profileScreen.get().openGame(appId)
                        }
                  }
            }

            LazyScreen{
                  id: appShelf
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  keep: Uninstaller.state === "working"     // so it's unpinned and gone from the list when it's done
                  sourceComponent: Component{ AppShelf{} }
            }

            LazyScreen{
                  id: profileScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ ProfileScreen{} }
            }

            LazyScreen{
                  id: networkScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ NetworkScreen{} }
            }

            LazyScreen{
                  id: bluetoothScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ BluetoothScreen{} }
            }

            LazyScreen{
                  id: storageScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ StorageScreen{} }
            }

            LazyScreen{
                  id: controllersScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ ControllerScreen{} }
            }

            LazyScreen{
                  id: systemScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{
                        SystemScreen{
                              onUpdateRequested: { systemScreen.close(); updateScreen.get().open(false) }   // one screen at a time
                        }
                  }
            }

            LazyScreen{
                  id: displaySoundScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ DisplaySoundScreen{} }
            }

            LazyScreen{
                  id: preferencesScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ PreferencesScreen{} }
            }

            LazyScreen{
                  id: searchScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{
                        SearchScreen{
                              onAppsFound: (title, apps) => appShelf.get().open(title, apps)
                              onGamesFound: (title, games) => shelf.get().open(title, games)
                        }
                  }
            }

            LazyScreen{
                  id: newsScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ NewsScreen{} }
            }

            LazyScreen{
                  id: addOnsScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  keep: OwnAddOns.state === "working" || Uninstaller.state === "working"   // so it says Installed after
                  sourceComponent: Component{ AddOnsScreen{} }
            }

            LazyScreen{
                  id: updateScreen
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ UpdateScreen{} }
            }

            LazyScreen{
                  id: pinShelf
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ PinShelf{} }
            }

            LazyScreen{
                  id: recentShelf
                  anchors.fill: parent
                  idle: !window.subScreenOpen
                  sourceComponent: Component{ RecentShelf{} }
            }

            PowerMenu{
                  id: powerMenu
                  anchors.fill: parent
            }

            // Sign Out (social tab, or X in the Guide): back to the login screen
            MessageCard{
                  id: signOutCard
                  anchors.fill: parent
                  title: "Sign Out"
                  message: "Sign out of " + profile.gamertag + "? Everything you have open will close, so save anything you're working on first."
                  defaultIndex: 1
                  options: [
                        {label: "Sign Out", run: () => Launcher.signOut()},
                        {label: "Cancel", run: () => {}}
                  ]
            }

            // An app a tile needs isn't installed (Discord on the social tab)
            MessageCard{
                  id: getAppCard
                  anchors.fill: parent
                  property string app
                  icon: "!"
                  title: app + " Isn't Installed"
                  message: "You need " + app + " for this. Get it, then come back here and it opens."
                  defaultIndex: 0
                  options: [
                        {label: "Get " + getAppCard.app, run: () => addOnsScreen.get().getNamed(getAppCard.app)},
                        {label: "Back", run: () => {}}
                  ]
            }

            // A newer ReDash360 on GitHub: what's new, and Update Now
            MessageCard{
                  id: updateCard
                  anchors.fill: parent
                  readonly property var changes: Updater.changes
                  icon: "↑"
                  title: "Update Available"
                  message: "ReDash360 has " + changes.length + (changes.length === 1 ? " new change:" : " new changes:")
                           + changes.slice(0, 4).map(change => "\n•  " + change.title).join("")
                           + (changes.length > 4 ? "\n   and " + (changes.length - 4) + " more" : "")
                  defaultIndex: 0
                  options: [
                        {label: Updater.canInstall ? "Update Now" : "See What's New", run: () => updateScreen.get().open(Updater.canInstall)},
                        {label: "Later", run: () => Updater.later()}
                  ]
            }

            // Installed while you were doing something else: restart to use it
            MessageCard{
                  id: restartCard
                  anchors.fill: parent
                  icon: "↑"
                  title: "Update Installed"
                  message: "Restart ReDash360 to use the new version. It only takes a moment."
                  defaultIndex: 0
                  options: [
                        {label: "Restart Now", run: () => Updater.restart()},
                        {label: "Later", run: () => {}}
                  ]
            }

            // Those two wait until you're on the dashboard with nothing else open
            Timer{
                  property string toldAbout: ""
                  property bool toldRestart: false
                  interval: 2000
                  repeat: true
                  running: true
                  onTriggered: {
                        if (!window.active || window.subScreenOpen || window.cardOpen || guide.visible)
                              return
                        if (Updater.worthTelling && Updater.latest !== toldAbout) {
                              toldAbout = Updater.latest
                              updateCard.open()
                        } else if (Updater.state === "done" && !toldRestart) {
                              toldRestart = true
                              restartCard.open()
                        }
                  }
            }

            Guide{
                  id: guide
                  anchors.fill: parent
                  gamertag: profile.gamertag
                  gamerpic: profile.gamerpic
                  onTabRequested: (index) => pages.currentIndex = index
                  onShelfRequested: shelf.get().open()
                  onQuitRequested: powerMenu.open()
                  onAchievementsRequested: profileScreen.get().openAchievements()
                  onRecentsRequested: recentShelf.get().open()
                  onProfileRequested: profileScreen.get().open()
                  onPreferencesRequested: preferencesScreen.get().open()
                  onSignOutRequested: signOutCard.open()
            }

            BatteryNotice{
                  anchors.fill: parent
            }
      }

      // The dashboard fades in from black when it starts, as it does after
      // signing in to the ReDash360 session: once it's had a moment to come
      // up on screen and its background picture is in (or if that's slow,
      // after a few seconds)
      Rectangle{
            id: curtain
            anchors.fill: parent
            z: 100
            color: "black"
            visible: opacity > 0

            property bool shown: false
            property bool waited: false
            readonly property bool ready: shown && (backgroundPicture.status !== Image.Loading || waited)
            onReadyChanged: if (ready) lift.start()

            NumberAnimation on opacity{
                  id: lift
                  running: false
                  to: 0
                  duration: 800
                  easing.type: Easing.InOutQuad
            }
            Timer{ interval: 400; running: true; onTriggered: curtain.shown = true }
            Timer{ interval: 3000; running: true; onTriggered: curtain.waited = true }
      }

      // Settings > Preferences > Dim Screen: dark after a while with nothing
      // pressed, while the dashboard is in front (ScreenDim); any button
      // brings it back
      Binding{ target: ScreenDim; property: "minutes"; value: Preferences.dimMinutes }
      Binding{ target: ScreenDim; property: "watching"; value: window.active }
      // Settings > Preferences > Performance While Playing (PerformanceMode)
      Binding{ target: PerformanceMode; property: "enabled"; value: Preferences.performanceWhilePlaying }
      Rectangle{
            id: dimmer
            anchors.fill: parent
            z: 99                               // over everything but the curtain
            color: "black"
            opacity: 0
            visible: opacity > 0
            states: State{
                  name: "dimmed"
                  when: ScreenDim.dimmed
                  PropertyChanges{ target: dimmer; opacity: 0.7 }
            }
            transitions: [
                  Transition{ to: "dimmed"; NumberAnimation{ property: "opacity"; duration: 1500; easing.type: Easing.InOutQuad } },
                  Transition{ to: ""; NumberAnimation{ property: "opacity"; duration: 250 } }
            ]
      }

      GuideOverlay{
            id: overlay
            gamertag: profile.gamertag
            gamerpic: profile.gamerpic
            onTabRequested: (index) => { window.showDashboard(); pages.currentIndex = index }
            onShelfRequested: { window.showDashboard(); shelf.get().open() }
            onQuitRequested: Launcher.exitToDesktop()
            onAchievementsRequested: { window.showDashboard(); profileScreen.get().openAchievements() }
            onRecentsRequested: { window.showDashboard(); recentShelf.get().open() }
            onProfileRequested: { window.showDashboard(); profileScreen.get().open() }
            onPreferencesRequested: { window.showDashboard(); preferencesScreen.get().open() }
            onSignOutRequested: { window.showDashboard(); signOutCard.open() }
      }
}