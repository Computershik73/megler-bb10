// About Megler: what it is, who made it, and those to thank. Reached from the swipe-down menu's About, and the last part of
// Settings shows the same.
import bb.cascades 1.3

Page {
    id: page

    titleBar: TitleBar {
        title: megler.t("settings.about")
    }

    ScrollView {
        Container {
            leftPadding: 30
            rightPadding: 30
            topPadding: 10
            bottomPadding: 40

            Label {
                multiline: true
                text: "Megler " + megler.version + "\n" + megler.t("bb10.about.device")
                textStyle.base: SystemDefaults.TextStyles.TitleText
            }

            Header { title: megler.t("settings.developer") }
            Label { text: megler.t("settings.developer.by"); textStyle.base: SystemDefaults.TextStyles.TitleText }
            Label { text: megler.t("settings.developer.by.detail"); multiline: true }
            Button { text: megler.t("settings.developer.profile"); horizontalAlignment: HorizontalAlignment.Fill; onClicked: megler.openUrl("https://4pda.to/forum/index.php?showuser=4458524") }
            Button { text: megler.t("settings.developer.channel"); horizontalAlignment: HorizontalAlignment.Fill; onClicked: megler.openUrl("https://t.me/cmplog") }
            Button { text: megler.t("settings.developer.donate"); horizontalAlignment: HorizontalAlignment.Fill; onClicked: megler.openUrl("https://pay.cloudtips.ru/p/83821e32") }
            Label { text: megler.t("settings.developer.outside") + " " + megler.t("settings.developer.outside.detail"); multiline: true; textStyle.base: SystemDefaults.TextStyles.SubtitleText }

            Header { title: megler.t("settings.thanks") }
            Label {
                multiline: true
                text: "vietsman (Alex Nguyen): " + megler.t("bb10.thanks.vietsman") + "\n\n"
                    + "LV: " + megler.t("settings.thanks.lv") + "\n\n"
                    + "mayconus: " + megler.t("settings.thanks.mayconus") + "\n\n"
                    + "zemonkamin (WinArchive): " + megler.t("settings.thanks.zemonkamin") + "\n\n"
                    + "a7ex-turcan: " + megler.t("settings.thanks.a7ex") + "\n\n"
                    + "Pedro1234-code: " + megler.t("settings.thanks.pedro") + "\n\n"
                    + "airisu-dev: " + megler.t("settings.thanks.airisu") + "\n\n"
                    + "vietsman: " + megler.t("settings.thanks.vietsman") + "\n\n"
                    + "Starkka15: " + megler.t("settings.thanks.starkka") + "\n\n"
                    + megler.t("settings.thanks.testers") + ": " + megler.tf("settings.thanks.testers.names", { "names": "wukenadela, DimaSWE, JOHN-decm, Jevil7452, Xaker-USSR, dascaluvlad01-ux, msydh, sur-f0x" })
            }
        }
    }
}
