// Megler's library: the apps added to it, what is being done, and the way to add more (the W10M shell's LibraryScreen).
import bb.cascades 1.3
import bb.system 1.2
import bb.cascades.pickers 1.0
import "notes.js" as Notes

NavigationPane {
    id: nav

    property int shown: -1
    // (The Update action asked for a check: what it answers is shown as a toast, or as the offer dialog.)
    property bool updating: false

    // (The swipe down from the top edge: About and Update, the app's own, in BB10's application menu.)
    Menu.definition: MenuDefinition {
        actions: [
            ActionItem {
                title: megler.t("settings.about")
                imageSource: "asset:///images/about.png"
                onTriggered: nav.push(aboutPageDef.createObject())
            },
            ActionItem {
                title: megler.t("app.update")
                imageSource: "asset:///images/update.png"
                onTriggered: {
                    nav.updating = true;
                    megler.checkOta();
                }
            }
        ]
    }

    // (Asked after every step of the library's and every compile: the list is made anew, and goes to its top, only where an app of it is another.)
    function showApps() {
        if (shown == megler.appsRevision) return;
        shown = megler.appsRevision;
        appsModel.clear();
        appsModel.append(megler.apps);
        emptyBox.visible = megler.apps.length == 0;
    }

    onPopTransitionEnded: page.destroy()

    Page {
        id: libraryPage
        titleBar: TitleBar {
            title: "Megler"
        }
        Container {
            layout: StackLayout {}
            // (Not visible: megler.busy: a hidden Container in the StackLayout still left its space behind once the
            // work was over, and the list stayed pushed down; the row collapses to nothing instead.)
            Container {
                preferredHeight: megler.busy ? 70 : 0
                leftPadding: megler.busy ? 20 : 0
                rightPadding: megler.busy ? 20 : 0
                topPadding: megler.busy ? 10 : 0
                layout: StackLayout {
                    orientation: LayoutOrientation.LeftToRight
                }
                ActivityIndicator {
                    visible: megler.busy
                    running: megler.busy
                    preferredWidth: 60
                    preferredHeight: 60
                }
                Label {
                    visible: megler.busy
                    text: megler.status
                    multiline: true
                    verticalAlignment: VerticalAlignment.Center
                    layoutProperties: StackLayoutProperties {
                        spaceQuota: 1
                    }
                }
                Button {
                    visible: megler.busy && megler.otaRuns
                    text: megler.t("ota.stop")
                    preferredWidth: 220
                    verticalAlignment: VerticalAlignment.Center
                    onClicked: megler.stopOta()
                }
            }
            Container {
                visible: megler.outdated > 0
                leftPadding: 20
                rightPadding: 20
                topPadding: 10
                Label {
                    text: megler.tn("library.outdated", megler.outdated, {})
                    multiline: true
                }
                Button {
                    text: megler.t("library.updateAll")
                    horizontalAlignment: HorizontalAlignment.Fill
                    onClicked: megler.updateAll()
                }
            }
            Container {
                visible: megler.setting("megler.googlePlay") == "yes" && !megler.googleServicesInstalled() && megler.googlePlayBundled()
                leftPadding: 20
                rightPadding: 20
                Label {
                    text: megler.t("googlePlay.pending")
                    multiline: true
                    textStyle.base: SystemDefaults.TextStyles.SubtitleText
                }
            }
            Container {
                id: emptyBox
                visible: false
                leftPadding: 30
                rightPadding: 30
                topPadding: 40
                Label {
                    text: megler.t("library.empty.title")
                    textStyle.base: SystemDefaults.TextStyles.TitleText
                }
                Label {
                    text: megler.t("library.empty")
                    multiline: true
                }
                Button {
                    text: megler.t("library.installApk")
                    horizontalAlignment: HorizontalAlignment.Fill
                    onClicked: picker.open()
                }
                Button {
                    text: megler.t("bb10.findDownloads")
                    horizontalAlignment: HorizontalAlignment.Fill
                    onClicked: nav.findDownloads()
                }
            }
            ListView {
                id: list
                dataModel: ArrayDataModel {
                    id: appsModel
                }
                listItemComponents: [
                    ListItemComponent {
                        type: ""
                        StandardListItem {
                            title: ListItemData.label
                            description: ListItemData.state
                            // (Its number alone: "55.0.19-34 [0] [PR] 1042324153" left "Google Play Stor" of the name. The app's page has it whole.)
                            status: ("" + ListItemData.version).split(" ")[0]
                            imageSource: ListItemData.icon || "asset:///images/android.png"
                        }
                    }
                ]
                onTriggered: {
                    var a = dataModel.data(indexPath);
                    var page = appPageDef.createObject();
                    page.nav = nav;
                    page.pkg = a.package;
                    nav.push(page);
                }
            }
        }
        actions: [
            ActionItem {
                title: megler.t("library.installApk")
                imageSource: "asset:///images/add.png"
                ActionBar.placement: ActionBarPlacement.Signature
                onTriggered: picker.open()
            },
            ActionItem {
                title: megler.t("bb10.refresh")
                imageSource: "asset:///images/refresh.png"
                ActionBar.placement: ActionBarPlacement.OnBar
                onTriggered: megler.refresh()
            },
            ActionItem {
                title: megler.t("bb10.findDownloads")
                imageSource: "asset:///images/downloads.png"
                ActionBar.placement: ActionBarPlacement.OnBar
                onTriggered: nav.findDownloads()
            },
            ActionItem {
                title: megler.t("app.sdcardZip")
                imageSource: "asset:///images/sdcard_install.png"
                onTriggered: zipPicker.open()
            },
            ActionItem {
                title: megler.t("app.sdcardRemove")
                imageSource: "asset:///images/sdcard_remove.png"
                onTriggered: {
                    removeAsk.title = megler.t("app.sdcard.remove.title");
                    removeAsk.body = megler.t("app.sdcard.remove");
                    removeAsk.show();
                }
            },
            ActionItem {
                title: megler.t("bb10.settings")
                imageSource: "asset:///images/settings.png"
                onTriggered: {
                    var p = settingsPageDef.createObject();
                    p.nav = nav;
                    nav.push(p);
                }
            },
            ActionItem {
                title: megler.t("bb10.log")
                imageSource: "asset:///images/log.png"
                onTriggered: nav.push(logPageDef.createObject())
            }
        ]
    }

    function freeSpace() {
        var p = freeSpacePageDef.createObject();
        p.nav = nav;
        nav.push(p);
    }

    // Android's Settings, "App permissions": an app's settings, which have them, or the apps to choose one of.
    function permissions(pkg) {
        while (nav.count() > 1) {
            var last = nav.at(nav.count() - 1);
            nav.remove(last);
            last.destroy();
        }
        if (!pkg) {
            toast.body = megler.t("bb10.permissions.choose");
            toast.show();
            return;
        }
        var p = appSettingsPageDef.createObject();
        p.pkg = pkg;
        p.appLabel = megler.app(pkg).label;
        p.ready = true;
        nav.push(p);
    }

    function findDownloads() {
        var files = megler.downloads();
        found.clearList();
        found.files = files;
        if (files.length == 0) {
            toast.body = megler.t("bb10.findDownloads.none");
            toast.show();
            return;
        }
        for (var i = 0; i < files.length; i++) found.appendItem(files[i].replace(/^.*\//, ""));
        found.show();
    }

    attachedObjects: [
        ComponentDefinition {
            id: appPageDef
            source: "AppPage.qml"
        },
        ComponentDefinition {
            id: settingsPageDef
            source: "SettingsPage.qml"
        },
        ComponentDefinition {
            id: appSettingsPageDef
            source: "AppSettingsPage.qml"
        },
        ComponentDefinition {
            id: logPageDef
            source: "LogPage.qml"
        },
        ComponentDefinition {
            id: aboutPageDef
            source: "AboutPage.qml"
        },
        ComponentDefinition {
            id: freeSpacePageDef
            source: "FreeSpacePage.qml"
        },
        FilePicker {
            id: picker
            type: FileType.Other
            title: megler.t("library.installApk")
            mode: FilePickerMode.Picker
            filter: [ "*.apk", "*.apks", "*.xapk", "*.apkm" ]
            directories: [ "/accounts/1000/shared/downloads" ]
            onFileSelected: {
                if (selectedFiles.length > 0) megler.addFile(selectedFiles[0]);
            }
        },
        SystemListDialog {
            id: found
            property variant files: []
            title: megler.t("bb10.findDownloads")
            selectionMode: ListSelectionMode.Multiple
            confirmButton.label: megler.t("install.button")
            cancelButton.label: megler.t("common.cancel")
            onFinished: {
                if (value != SystemUiResult.ConfirmButtonSelection) return;
                var picked = selectedIndices;
                for (var i = 0; i < picked.length; i++) megler.addFile(files[picked[i]]);
            }
        },
        SystemToast {
            id: toast
        },
        SystemDialog {
            id: googlePlay
            title: megler.t("googlePlay.title")
            body: megler.t("googlePlay.message") + "\n\n" + megler.t("googlePlay.slow")
            confirmButton.label: megler.t("googlePlay.install")
            cancelButton.label: megler.t("googlePlay.microg")
            onFinished: if (value == SystemUiResult.ConfirmButtonSelection || value == SystemUiResult.CancelButtonSelection) megler.answerGooglePlay(value == SystemUiResult.ConfirmButtonSelection)
        },
        SystemDialog {
            id: otaOffer
            property string version
            title: "Megler " + version
            confirmButton.label: megler.t("ota.download")
            cancelButton.label: megler.t("ota.later")
            onFinished: if (value == SystemUiResult.ConfirmButtonSelection) megler.downloadOta()
        },
        SystemDialog {
            id: failed
            confirmButton.label: megler.t("common.ok")
            cancelButton.label: ""
        },
        // A ZIP into the shared storage, /sdcard, and what it put there taken away again; the library keeps the folders
        // unpacked under its own "sdcard" name (there is no one app to keep them for).
        FilePicker {
            id: zipPicker
            type: FileType.Other
            title: megler.t("app.pickZip")
            mode: FilePickerMode.Picker
            filter: [ "*.zip", "*.ZIP" ]
            directories: [ "/accounts/1000/shared/downloads" ]
            onFileSelected: {
                if (selectedFiles.length == 0) return;
                folder.zip = selectedFiles[0];
                folder.body = megler.t("app.sdcardZip.message");
                folder.show();
            }
        },
        SystemPrompt {
            id: folder
            property string zip
            title: megler.t("app.sdcardZip.title")
            confirmButton.label: megler.t("app.sdcardZip")
            cancelButton.label: megler.t("common.cancel")
            onFinished: {
                if (value != SystemUiResult.ConfirmButtonSelection) return;
                megler.dataZip("sdcard", folder.zip, "sdcard", inputFieldTextEntry().replace(/^[\/ ]+|[\/ ]+$/g, ""));
            }
        },
        SystemDialog {
            id: removeAsk
            confirmButton.label: megler.t("common.ok")
            cancelButton.label: megler.t("common.cancel")
            onFinished: {
                if (value == SystemUiResult.ConfirmButtonSelection) megler.dataZip("sdcard", "", "remove", "");
            }
        },
        SystemDialog {
            id: told
            confirmButton.label: megler.t("common.ok")
            cancelButton.label: ""
        }
    ]

    // What Unpack ZIP to SD Card or Remove from SD Card did, said as the W10M shell says it (the core's JSON after
    // "result: "); the steps' package is the "sdcard" the library names them by.
    function zipDone(what, p, ok, message) {
        var at = message.indexOf("result: "), r = null;
        if (at >= 0) {
            try { r = JSON.parse(message.substring(at + 8).split("\n")[0]); } catch (e) { r = null; }
        }
        if (!ok || !r || !r.ok) {
            told.title = megler.t(what == "sdcard-remove" ? "app.sdcard.remove.failed.title" : "app.sdcard.failed.title");
            told.body = r && r.error ? r.error : (ok ? megler.t("app.data.zipUnreadable") : message);
        } else if (what == "sdcard-remove") {
            told.title = r.failed ? megler.t("app.sdcard.partly.title") : megler.t("app.sdcard.removed.title");
            told.body = r.failed ? megler.tn("app.sdcard.partly", r.failed, {}) : r.files ? megler.tn("app.sdcard.removed", r.files, { "size": Math.round((r.bytes || 0) / 1048576) + " MB" })
                : megler.t("app.sdcard.nothing");
        } else {
            told.title = megler.t("app.sdcard.done.title");
            told.body = megler.tn("app.data.doneSdcard", r.files, { "size": Math.round(r.bytes / 1048576) + " MB", "folder": "/sdcard" });
        }
        told.show();
    }

    onCreationCompleted: {
        showApps();
        megler.askGooglePlay.connect(function () { googlePlay.show(); });
        megler.askFreeSpace.connect(function () { nav.freeSpace(); });
        megler.askPermissions.connect(function (pkg) { nav.permissions(pkg); });
        megler.cacheCleared.connect(function (pkg, done) {
            toast.body = megler.tf(done ? "app.clearCache.done" : "app.clearCache.asked", { "app": megler.app(pkg).label || pkg });
            toast.show();
        });
        megler.otaChanged.connect(function () {
            if (!nav.updating || megler.otaRuns) return;
            nav.updating = false;
            toast.body = megler.otaState;
            toast.show();
        });
        megler.otaOffer.connect(function (version, size, notes) {
            nav.updating = false;
            var news = Notes.plain(notes, megler.languageName(), 1500);
            otaOffer.version = version;
            otaOffer.body = megler.tf("bb10.ota.offer", { "version": version, "current": megler.version, "size": size })
                + (news ? "\n\n" + megler.t("ota.offer.news") + "\n" + news : "");
            otaOffer.show();
        });
        megler.appsChanged.connect(showApps);
        megler.finished.connect(function (what, pkg, ok, message) {
            if ((what == "sdcard-zip" || what == "sdcard-remove") && pkg.split("|")[0] == "sdcard") {
                zipDone(what, pkg, ok, message);
                return;
            }
            if (what == "inbox" || what == "android-root" || what == "root-check" || what == "ota") {
                if (what == "ota") nav.updating = false;
                if (!ok) {
                    failed.title = megler.t("bb10.failed.title");
                    failed.body = message;
                    failed.show();
                }
                return;
            }
            if (ok) {
                if (what == "import") toast.body = megler.tf("bb10.done.import", { "app": megler.app(pkg).label || pkg });
                else if (what == "home") toast.body = megler.tf("bb10.done.home", { "app": megler.app(pkg).label || pkg });
                else if (what == "save-logs") toast.body = megler.tf("bb10.log.saved", { "name": message.replace(/[\s\S]*saved: /, "").replace(/\n[\s\S]*/, "") });
                else if (what == "clear-data") toast.body = megler.tf("app.clearData.asked", { "app": megler.app(pkg).label || pkg });
                else if (what == "remove") toast.body = megler.t("app.gone");
                else if (what == "uninstall") toast.body = megler.t("separate.uninstalled");
                else return;
                toast.show();
            } else {
                failed.title = megler.t("bb10.failed.title");
                failed.body = message;
                failed.show();
            }
        });
    }
}
