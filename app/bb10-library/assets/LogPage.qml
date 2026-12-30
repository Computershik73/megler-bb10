// The log (the W10M shell's LogScreen): the library's own, or an app's (logs/<package>.log in Megler's shared folder).
import bb.cascades 1.3

Page {
    id: page
    property string pkg

    function load() { text.text = pkg ? megler.appLogText(pkg) : megler.logText(); }

    onPkgChanged: load()

    titleBar: TitleBar {
        title: megler.t("bb10.log")
    }

    ScrollView {
        id: scroll
        TextArea {
            id: text
            editable: false
            textStyle.fontFamily: "Monospace"
            textStyle.base: SystemDefaults.TextStyles.SmallText
        }
    }

    actions: [
        ActionItem {
            title: megler.t("bb10.refresh")
            imageSource: "asset:///images/refresh.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: page.load()
        },
        ActionItem {
            title: megler.t("log.saveAll")
            imageSource: "asset:///images/save.png"
            ActionBar.placement: ActionBarPlacement.OnBar
            onTriggered: megler.saveLogs()
        }
    ]

    onCreationCompleted: load()
}
