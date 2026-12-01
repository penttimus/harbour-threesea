// SPDX-License-Identifier: AGPL-3.0-only
import QtQuick 2.6
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0
import harbour.threesea 1.0
import "EmojiPickerData.js" as EmojiData
import "EmojiSearch.js" as EmojiSearch
import "Errors.js" as Errors
import "Format.js" as Fmt

// Threema's emoji picker in place of the keyboard (Android's EmojiPicker), looking like the
// keyboard: its tinted background and top line, tabs as keys. Tabs: search, recently used,
// Threema's categories, the favourite GIFs and stickers (ours: Android has neither); backspace at
// the right (repeats while held). Long press an emoji for its skin tones (a context menu, like a bubble's reactions). Threema's pictures always
// (the "emoji style" setting is about how text is drawn; the picker shows Threema's collection).
// Searching needs the keyboard: the panel then shrinks to the search field and a few results above
// it (`searchHeight`), like Android's.
Item {
    id: panel

    signal emojiPicked(string emoji)
    signal backspace()
    signal gifPicked(var id)
    signal stickerPicked(var id)
    // Swiped down at the top of its content, like the keyboard (the chat closes the panel).
    signal closeRequested()

    // A finger moved down this far from where it pressed, with the content at its top (Silica's
    // grids don't take that drag, so the item under the finger sees it): close.
    property real pressY
    function pressed(item, mouse) {
        pressY = item.mapToItem(panel, mouse.x, mouse.y).y
    }
    function moved(item, mouse, view) {
        if ((!view || view.atYBeginning)
                && item.mapToItem(panel, mouse.x, mouse.y).y - pressY > Theme.itemSizeSmall) {
            closeRequested()
        }
    }

    // Picking a reaction (a bubble's menu → more emoji): emoji only, no GIF tab, no backspace.
    property bool reactionMode: false

    // -1: recently used, 0..8: the categories, 9: GIFs, 10: stickers.
    property int tab: 0
    property var recent: []
    property var gifs: []
    property var stickers: []

    readonly property int gifTab: EmojiData.names.length
    readonly property int stickerTab: gifTab + 1
    // The favourites' tabs share one grid; what differs is named by the kind.
    readonly property bool favouriteTab: tab === gifTab || tab === stickerTab
    readonly property string favouriteKind: tab === stickerTab ? "sticker" : "gif"
    readonly property var favourites: tab === stickerTab ? stickers : gifs

    property bool searching: false
    property bool searchReady: false
    // How many rows of results fit beside the keyboard.
    property int searchRows: 2
    readonly property real searchHeight: topLine.height + searchField.height + searchRows * grid.cell

    function startSearch() {
        searching = true
        searchField.forceActiveFocus()
        EmojiSearch.load(Qt.resolvedUrl("../../emojis/search/"), Qt.locale().name, function(ok) {
            panel.searchReady = ok
        })
    }
    function endSearch() {
        if (!searching) return
        // Tapped into the chat's input instead, the keyboard is that input's now.
        var typing = searchField.activeFocus
        searching = false
        searchField.text = ""
        searchField.focus = false
        if (typing) Qt.inputMethod.hide()
        grid.positionViewAtBeginning()
    }

    // Each chat has a panel, most are never opened: the emoji list is read at the first opening.
    property bool opened: false

    function load() {
        opened = true
        // Opens on the recently used, if any (set once: picking must not switch tabs).
        backend.call("recentEmoji", {}, function(ok, result) {
            if (!ok) return
            panel.recent = result.emoji
            if (!panel.favouriteTab || panel.reactionMode) {
                panel.tab = result.emoji.length > 0 ? -1 : Math.max(Math.min(panel.tab, panel.gifTab - 1), 0)
            }
        })
        backend.call("gifFavourites", {}, function(ok, result) { if (ok) panel.setFavourites("gif", result.favourites) })
        backend.call("stickerFavourites", {}, function(ok, result) {
            if (ok) panel.setFavourites("sticker", result.favourites)
        })
    }

    // The grid builds its tiles anew from a new list: only for a list that did change, and where
    // the view was, so removing one of many GIFs doesn't throw you back to the first.
    function setFavourites(kind, list) {
        if (JSON.stringify(list) === JSON.stringify(kind === "sticker" ? stickers : gifs)) return
        var position = favouriteGrid.contentY
        if (kind === "sticker") stickers = list
        else gifs = list
        favouriteGrid.contentY = position
        favouriteGrid.returnToBounds()
    }

    function pick(emoji) {
        emojiPicked(emoji)
        backend.call("useEmoji", { emoji: emoji }, function(ok, result) {
            // Keep the recent tab as it is while it shows (it would jump under the finger).
            if (ok && panel.tab !== -1) panel.recent = result.emoji
        })
    }

    // Here, not in the context menu: its scope is gone when the remorse runs out.
    function removeFavourite(tile, kind, id) {
        tile.remorseDelete(function() {
            backend.call(kind === "sticker" ? "removeStickerFavourite" : "removeGifFavourite",
                         { favourite: id }, function(ok, result) {
                if (ok) panel.setFavourites(kind, result.favourites)
            })
        })
    }
    function addFromDevice() {
        pageStack.push(favouriteKind === "sticker" ? stickerPicker : gifPicker)
    }

    // The theme's icon where one fits, else ours (scripts/make-ui-icons.py).
    readonly property var themeIcons: ({ recent: "history", people: "contact", activity: "game-controller", travel: "car" })
    function iconSource(name) {
        return themeIcons[name] ? "image://theme/icon-m-" + themeIcons[name]
                                : Qt.resolvedUrl("../icons/emoji-" + name + ".png")
    }

    // The grid's items: [text, cell, tones?].
    readonly property var items: {
        if (!opened) return []
        if (searching) return searchReady ? EmojiSearch.search(searchField.text) : []
        if (tab === -1) {
            var list = []
            for (var i = 0; i < recent.length; ++i) {
                var ranges = Fmt.emojiRanges(recent[i])
                if (ranges.length === 1) list.push([recent[i], ranges[0].cell])
            }
            return list
        }
        if (tab >= 0 && tab < gifTab) return EmojiData.items(tab)
        return []
    }

    Component {
        id: gifPicker
        ImagePickerPage {
            //% "Add GIF"
            title: qsTrId("threesea-he-add-gif")
            onSelectedContentPropertiesChanged: backend.addGifFavourite(selectedContentProperties.filePath,
                                                                        function(ok, result, kind, message) {
                if (ok) {
                    panel.setFavourites("gif", result.favourites)
                } else {
                    Notices.show(Errors.text(kind, message), Notice.Long, Notice.Center)
                }
            })
        }
    }
    Component {
        id: stickerPicker
        ImagePickerPage {
            //% "Add sticker"
            title: qsTrId("threesea-he-add-sticker")
            // Only a picture with a transparent background is kept (the core says `notSticker`).
            onSelectedContentPropertiesChanged: backend.addStickerFavourite(selectedContentProperties.filePath,
                                                                            function(ok, result, kind, message) {
                if (ok) {
                    panel.setFavourites("sticker", result.favourites)
                } else {
                    Notices.show(Errors.text(kind, message), Notice.Long, Notice.Center)
                }
            })
        }
    }

    // The keyboard's background: the highlight colour over the page, a little stronger towards
    // the bottom, under a line in the highlight colour.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.rgba(Theme.highlightBackgroundColor, 0.3) }
            GradientStop { position: 1.0; color: Theme.rgba(Theme.highlightBackgroundColor, 0.42) }
        }
    }
    Rectangle {
        id: topLine
        width: parent.width
        height: Math.round(Theme.paddingSmall)
        color: Theme.highlightBackgroundColor
    }

    // Tabs as keyboard keys: the current one on a key's background.
    Row {
        id: tabs
        anchors.top: topLine.bottom
        visible: !panel.searching
        width: closeButton.x
        height: Theme.itemSizeSmall
        readonly property real cellWidth: Math.floor(width / (EmojiData.names.length
                                                             + (panel.reactionMode ? 2 : 5)))
        readonly property real iconSize: Math.min(Theme.iconSizeSmallPlus, Math.round(cellWidth * 0.7))

        MouseArea {
            id: searchKey
            width: tabs.cellWidth
            height: tabs.height
            onPressed: panel.pressed(searchKey, mouse)
            onPositionChanged: panel.moved(searchKey, mouse, null)
            onClicked: panel.startSearch()
            Icon {
                anchors.centerIn: parent
                width: tabs.iconSize
                height: width
                sourceSize.width: width
                sourceSize.height: height
                highlighted: searchKey.pressed
                source: "image://theme/icon-m-search"
            }
        }
        Repeater {
            model: EmojiData.names.length + (panel.reactionMode ? 1 : 3)
            MouseArea {
                id: tabKey
                readonly property int tabIndex: index - 1
                readonly property bool current: panel.tab === tabIndex
                width: tabs.cellWidth
                height: tabs.height
                onPressed: panel.pressed(tabKey, mouse)
                onPositionChanged: panel.moved(tabKey, mouse, null)
                onClicked: {
                    panel.tab = tabIndex
                    grid.positionViewAtBeginning()
                }
                Rectangle {
                    anchors {
                        fill: parent
                        topMargin: Theme.paddingSmall
                        bottomMargin: Theme.paddingSmall
                        leftMargin: Theme.paddingSmall / 2
                        rightMargin: Theme.paddingSmall / 2
                    }
                    radius: Theme.paddingSmall
                    visible: tabKey.pressed || tabKey.current
                    color: tabKey.pressed ? Theme.highlightBackgroundColor : Theme.primaryColor
                    opacity: tabKey.pressed ? 0.6 : 0.17
                }
                Icon {
                    anchors.centerIn: parent
                    width: tabs.iconSize
                    height: width
                    sourceSize.width: width
                    sourceSize.height: height
                    highlighted: tabKey.current
                    source: panel.iconSource(tabKey.tabIndex === -1 ? "recent"
                                             : tabKey.tabIndex === panel.gifTab ? "gif"
                                             : tabKey.tabIndex === panel.stickerTab ? "sticker"
                                             : EmojiData.names[tabKey.tabIndex])
                }
            }
        }
        // Backspace, repeating while held like the keyboard's.
        MouseArea {
            id: backspaceKey
            visible: !panel.reactionMode
            width: parent.width - (EmojiData.names.length + 4) * tabs.cellWidth
            height: tabs.height
            onPressed: {
                panel.backspace()
                repeat.interval = 500
                repeat.start()
            }
            onReleased: repeat.stop()
            onCanceled: repeat.stop()
            Timer {
                id: repeat
                repeat: true
                onTriggered: {
                    interval = 80
                    panel.backspace()
                }
            }
            Icon {
                anchors.centerIn: parent
                width: tabs.iconSize
                height: width
                sourceSize.width: width
                sourceSize.height: height
                highlighted: backspaceKey.pressed
                source: "image://theme/icon-m-backspace"
            }
        }
    }

    IconButton {
        id: closeButton
        anchors.top: topLine.bottom
        anchors.right: parent.right
        width: Theme.itemSizeSmall
        height: panel.searching ? searchField.height : tabs.height
        icon.source: "image://theme/icon-m-dismiss"
        onClicked: panel.closeRequested()
    }

    SearchField {
        id: searchField
        anchors.top: topLine.bottom
        width: closeButton.x
        visible: panel.searching
        // What is around it doesn't scroll: this is the keyboard's place.
        autoScrollEnabled: false
        // Picking an emoji leaves the keyboard up for the next word.
        focusOutBehavior: FocusBehavior.KeepFocus
        canHide: true
        onHideClicked: panel.endSearch()
        EnterKey.iconSource: "image://theme/icon-m-enter-close"
        EnterKey.onClicked: focus = false
    }

    SilicaGridView {
        id: grid
        visible: panel.searching || !panel.favouriteTab
        anchors {
            top: panel.searching ? searchField.bottom : tabs.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        clip: true
        readonly property real cell: Math.floor(width / Math.max(1, Math.floor(width / Theme.itemSizeSmall)))
        cellWidth: cell
        cellHeight: cell
        model: panel.items
        delegate: GridItem {
            id: emojiItem
            readonly property var tones: modelData.length > 2 ? modelData[2] : null
            width: grid.cellWidth
            contentHeight: grid.cellHeight
            onClicked: panel.pick(modelData[0])
            onPressed: panel.pressed(emojiItem, mouse)
            onPositionChanged: panel.moved(emojiItem, mouse, grid)
            menu: tones ? toneMenu : null
            Image {
                anchors.centerIn: parent
                width: Theme.iconSizeMedium
                height: width
                sourceSize.width: width
                sourceSize.height: height
                asynchronous: true
                source: "image://emoji/" + modelData[1]
            }
            Component {
                id: toneMenu
                ContextMenu {
                    id: menu
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        Repeater {
                            model: [[modelData[0], modelData[1]]].concat(emojiItem.tones)
                            BackgroundItem {
                                width: Math.min(Theme.itemSizeMedium, Math.floor(grid.width / 6))
                                height: Theme.itemSizeSmall
                                onClicked: {
                                    panel.pick(modelData[0])
                                    menu.close()
                                }
                                Image {
                                    anchors.centerIn: parent
                                    width: Theme.iconSizeMedium
                                    height: width
                                    sourceSize.width: width
                                    sourceSize.height: height
                                    source: "image://emoji/" + modelData[1]
                                }
                            }
                        }
                    }
                }
            }
        }
        VerticalScrollDecorator { }
    }

    // The favourite GIFs or stickers: tap sends, long press removes, the last tile adds one.
    SilicaGridView {
        id: favouriteGrid
        visible: !panel.searching && panel.favouriteTab && panel.favourites.length > 0
        anchors.fill: grid
        clip: true
        readonly property real cell: Math.floor(width / Math.max(1, Math.floor(width / Theme.itemSizeHuge)))
        readonly property bool stickers: panel.favouriteKind === "sticker"
        cellWidth: cell
        cellHeight: cell
        // The last tile adds one from the device.
        model: visible ? panel.favourites.concat([null]) : []
        delegate: GridItem {
            id: tile
            // What the tile was made for: the tab may change under a remorse.
            readonly property string kind: panel.favouriteKind
            width: favouriteGrid.cellWidth
            contentHeight: favouriteGrid.cellHeight
            onClicked: {
                if (!modelData) panel.addFromDevice()
                else if (kind === "sticker") panel.stickerPicked(modelData.id)
                else panel.gifPicked(modelData.id)
            }
            menu: modelData ? removeMenu : null
            onPressed: panel.pressed(tile, mouse)
            onPositionChanged: panel.moved(tile, mouse, favouriteGrid)
            Component {
                id: removeMenu
                ContextMenu {
                    MenuItem {
                        //% "Remove"
                        text: qsTrId("threesea-me-remove-gif")
                        onClicked: panel.removeFavourite(tile, tile.kind, modelData.id)
                    }
                }
            }
            Icon {
                visible: !modelData
                anchors.centerIn: parent
                source: "image://theme/icon-m-add"
                highlighted: tile.highlighted
            }
            // A sticker whole, on the panel as it is in a chat; a GIF until it plays over it.
            Image {
                visible: !!modelData && (favouriteGrid.stickers || !animation.ready)
                anchors.fill: parent
                anchors.margins: favouriteGrid.stickers ? Theme.paddingMedium : Theme.paddingSmall / 2
                fillMode: favouriteGrid.stickers ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                clip: true
                asynchronous: true
                cache: false
                sourceSize.width: favouriteGrid.cell
                sourceSize.height: favouriteGrid.cell
                source: modelData ? "image://threesea/" + tile.kind + "/" + modelData.id : ""
                opacity: tile.highlighted ? Theme.opacityHigh : 1
            }
            // Only what is on screen plays, and nothing while the grid moves: the thumbnails
            // are there for that, and a list of many GIFs stays as quick as a list of a few.
            AnimatedMedia {
                id: animation
                anchors.fill: parent
                anchors.margins: Theme.paddingSmall / 2
                visible: !!modelData && !favouriteGrid.stickers
                favourite: modelData && !favouriteGrid.stickers ? modelData.id : -1
                onDemand: true
                playing: backend.autoPlayGifs && Qt.application.state === Qt.ApplicationActive
                         && visible && !favouriteGrid.moving
                         && tile.y + tile.height > favouriteGrid.contentY
                         && tile.y < favouriteGrid.contentY + favouriteGrid.height
                opacity: tile.highlighted ? Theme.opacityHigh : 1
            }
        }
        VerticalScrollDecorator { }
    }

    Label {
        anchors.centerIn: grid
        visible: panel.searching && panel.searchReady && grid.count === 0 && searchField.text.trim().length > 0
        color: Theme.secondaryHighlightColor
        //% "No emoji found"
        text: qsTrId("threesea-la-no-emoji-found")
    }

    // Nothing to show: centred in the panel (ViewPlaceholder centres on the page).
    Column {
        anchors {
            left: parent.left
            right: parent.right
            verticalCenter: grid.verticalCenter
        }
        spacing: Theme.paddingLarge
        visible: !panel.searching
                 && ((panel.tab === -1 && grid.count === 0) || (panel.favouriteTab && panel.favourites.length === 0))
        InfoLabel {
            text: panel.tab === panel.gifTab
                  //% "No favourite GIFs"
                  ? qsTrId("threesea-la-no-gif-favourites")
                  : panel.tab === panel.stickerTab
                  //% "No favourite stickers"
                  ? qsTrId("threesea-la-no-sticker-favourites")
                  //% "No emoji used yet"
                  : qsTrId("threesea-la-no-recent-emoji")
        }
        Label {
            visible: panel.favouriteTab
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            // Small: three lines of it and the button still fit the panel (the German and the
            // sticker's are that long).
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            text: panel.tab === panel.stickerTab
                  //% "Long press a sticker in a chat to add it, or add a transparent picture from this device."
                  ? qsTrId("threesea-la-no-sticker-favourites-hint")
                  //% "Long press a GIF in a chat to add it, or add one from this device."
                  : qsTrId("threesea-la-no-gif-favourites-hint")
        }
        Button {
            visible: panel.favouriteTab
            anchors.horizontalCenter: parent.horizontalCenter
            text: panel.tab === panel.stickerTab ? qsTrId("threesea-he-add-sticker") : qsTrId("threesea-he-add-gif")
            onClicked: panel.addFromDevice()
        }
    }
}
